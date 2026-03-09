#include "wifi_html.h"
#include <DHT.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

// ==========================================
// CONFIGURACIÓN DE PINES
// ==========================================
#define PIN_SUELO 4
#define PIN_DHT 5
#define PIN_RELE_RIEGO 6
#define PIN_RELE_CALEF 7
#define PIN_RELE_EXTRAC 8
#define PIN_RELE_LUZ 9

#define DHTTYPE DHT22
DHT dht(PIN_DHT, DHTTYPE);

// ==========================================
// CONSTANTES Y OBJETOS GLOBALES
// ==========================================
const byte DNS_PORT = 53;
const char *AP_SSID = "🌿 Invernadero Setup";

WebServer server(80);
DNSServer dnsServer;
Preferences preferences;

// Variables Globales de Estado del Clima (protegidas por mutex si es necesario,
// pero al ser single core y lectura de 32 bits, la escritura suele ser
// atómica).
volatile float global_temp = 0.0;
volatile float global_hum_aire = 0.0;
volatile int global_hum_suelo = 0; // 0-100%

// Configuración de Control
int setpoint_temp = 25;      // 25°C
int setpoint_hum_aire = 60;  // 60% rH max
int setpoint_hum_suelo = 40; // 40% (regar si baja de aquí)

// Variables de estado del captive portal
bool isConfigMode = false;
String currentSSID = "";
String currentPWD = "";

// Lógica de testeo de Wi-Fi Asíncrono
volatile bool testing_wifi = false;
int wifi_test_result = 0; // 0 = testing/idle, 1 = connected, 2 = failed
String test_ssid = "";
String test_pwd = "";
unsigned long startTestTime = 0;

// Handles de Tareas (FreeRTOS)
TaskHandle_t TaskCommsHandle = NULL;
TaskHandle_t TaskSensoresHandle = NULL;
TaskHandle_t TaskControlHandle = NULL;

// ==========================================
// DECLARACIONES
// ==========================================
void initHardware();
void loadWiFiCredentials();
void saveWiFiCredentials(String ssid, String pwd);
bool connectToWiFi();
void startCaptivePortal();
void setupRouting();

void TaskComunicaciones(void *pvParameters);
void TaskSensores(void *pvParameters);
void TaskControl(void *pvParameters);

// ==========================================
// SETUP PRINCIPAL
// ==========================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n--- INVERNADERO OS (ESP32-C3) ---");

  initHardware();
  loadWiFiCredentials();

  if (currentSSID == "" || !connectToWiFi()) {
    startCaptivePortal();
  } else {
    Serial.println("Conexión inicial exitosa. Iniciando modo normal...");
    // TODO UI: En el futuro podemos levantar un WebSocket aquí
  }

  // === CREACIÓN DE TAREAS FreeRTOS ===

  // 1. Tarea de Sensores (Prioridad Media: 2)
  xTaskCreate(TaskSensores, "TaskSensores", 4096, NULL, 2, &TaskSensoresHandle);

  // 2. Tarea de Control de Relés (Prioridad Alta: 3)
  xTaskCreate(TaskControl, "TaskControl", 4096, NULL, 3, &TaskControlHandle);

  // 3. Tarea de Comunicaciones (Prioridad Baja: 1, nunca bloquea a los relés)
  xTaskCreate(TaskComunicaciones, "TaskComms", 4096, NULL, 1, &TaskCommsHandle);
}

void loop() {
  vTaskDelete(NULL); // Eliminamos loop() para liberar la tarea IDLE
}

// ==========================================
// HARDWARE
// ==========================================
void initHardware() {
  pinMode(PIN_RELE_RIEGO, OUTPUT);
  digitalWrite(PIN_RELE_RIEGO, LOW);
  pinMode(PIN_RELE_CALEF, OUTPUT);
  digitalWrite(PIN_RELE_CALEF, LOW);
  pinMode(PIN_RELE_EXTRAC, OUTPUT);
  digitalWrite(PIN_RELE_EXTRAC, LOW);
  pinMode(PIN_RELE_LUZ, OUTPUT);
  digitalWrite(PIN_RELE_LUZ, LOW);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  dht.begin();
}

// ==========================================
// GESTIÓN DE CONFIGURACIÓN
// ==========================================
void loadWiFiCredentials() {
  preferences.begin("wifi_cfg", true); // true = solo lectura
  currentSSID = preferences.getString("ssid", "");
  currentPWD = preferences.getString("pwd", "");
  preferences.end();
}

void saveWiFiCredentials(String ssid, String pwd) {
  preferences.begin("wifi_cfg", false);
  preferences.putString("ssid", ssid);
  preferences.putString("pwd", pwd);
  preferences.end();
  currentSSID = ssid;
  currentPWD = pwd;
}

// ==========================================
// RED W-IFI
// ==========================================
bool connectToWiFi() {
  if (currentSSID == "")
    return false;

  WiFi.mode(WIFI_STA);
  WiFi.begin(currentSSID.c_str(), currentPWD.c_str());

  int attempts = 0;
  Serial.print("Conectando...");
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\nIP Local: %s\n", WiFi.localIP().toString().c_str());
    return true;
  }
  return false;
}

void startCaptivePortal() {
  Serial.println("Iniciando Modo AP+STA (Portal Cautivo)...");
  isConfigMode = true;

  // Forzamos IP estática a 4.3.2.1 antes de levantar la red para evitar bugs en
  // ESP32
  IPAddress apIP(4, 3, 2, 1);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));

  WiFi.softAP(AP_SSID);

  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());

  setupRouting();
  server.begin();
}

// ==========================================
// ENRUTAMIENTO WEB
// ==========================================
void setupRouting() {
  server.on("/", HTTP_GET,
            []() { server.send(200, "text/html", captive_html); });
  // Para auto-popup
  server.on("/generate_204", HTTP_GET,
            []() { server.send(200, "text/html", captive_html); });
  server.on("/hotspot-detect.html", HTTP_GET,
            []() { server.send(200, "text/html", captive_html); });

  server.on("/scan", HTTP_GET, []() {
    Serial.println("Petición de escaneo recibida. Liberando radio STA...");
    WiFi.disconnect(false, false); // Abortar intentos atascados sin matar el AP
    vTaskDelay(
        pdMS_TO_TICKS(150)); // Pausa de 150ms para que la antena se libere

    WiFi.scanDelete();           // Limpiar historial
    int n = WiFi.scanNetworks(); // Escaneo normal
    String json = "[";
    for (int i = 0; i < n; ++i) {
      if (i > 0)
        json += ",";
      json += "{\"ssid\":\"" + WiFi.SSID(i) +
              "\",\"rssi\":" + String(WiFi.RSSI(i)) + "}";
    }
    json += "]";
    server.send(200, "application/json", json);
  });

  server.on("/save", HTTP_POST, []() {
    if (server.hasArg("ssid") && server.hasArg("password")) {
      test_ssid = server.arg("ssid");
      test_pwd = server.arg("password");

      // Iniciamos bandera de prueba para que FreeRTOS intente conectar
      // asincronicamente
      testing_wifi = true;
      wifi_test_result = 0;
      startTestTime = millis();

      Serial.printf("Petición de prueba para SSID: %s\n", test_ssid.c_str());
      server.send(200, "application/json", "{\"status\":\"testing\"}");
    } else {
      server.send(400, "application/json", "{\"status\":\"error\"}");
    }
  });

  // Punto final que consulta el JavaScript cada 2 segundos
  server.on("/status", HTTP_GET, []() {
    if (wifi_test_result == 0) {
      server.send(200, "application/json", "{\"status\":\"connecting\"}");
    } else if (wifi_test_result == 1) {
      String json = "{\"status\":\"connected\",\"ip\":\"" +
                    WiFi.localIP().toString() + "\"}";
      server.send(200, "application/json", json);
    } else {
      server.send(200, "application/json", "{\"status\":\"failed\"}");
    }
  });

  server.onNotFound([]() {
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/",
                      true);
    server.send(302, "text/plain", "Redirigiendo...");
  });
}

// ==========================================
// TAREAS FreeRTOS
// ==========================================

// 1. LECTURA DE SENSORES
void TaskSensores(void *pvParameters) {
  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t dhtFrequency =
      pdMS_TO_TICKS(2500); // DHT22 no debe leerse a más de 0.5Hz (cada 2 seg)

  // Variables para filtro capacitivo
  const int NUM_MUESTRAS = 64;
  int suelo_adc = 0;

  // Valores de calibración del sensor V2.0 (Ajustables luego por EEPROM)
  // ESTOS VALORES DEPENDEN DE TU PLACA EXACTA,
  // Valor cuando está 100% seco al aire:
  int adc_seco = 3200;
  // Valor cuando está sumergido 80% en agua:
  int adc_mojado = 1400;

  while (true) {
    // A) LEER DHT22 (Aire)
    float t = dht.readTemperature();
    float h = dht.readHumidity();

    if (!isnan(t) && !isnan(h)) {
      global_temp = t;
      global_hum_aire = h;
    } else {
      Serial.println("Error leyendo DHT22. (Cable desconectado o ruido)");
    }

    // B) LEER SUELO: Oversampling de 64 muestras
    long suma_suelo = 0;
    for (int i = 0; i < NUM_MUESTRAS; i++) {
      suma_suelo += analogRead(PIN_SUELO);
      // un delay minimo para dar tiempo al ADC interno
      vTaskDelay(pdMS_TO_TICKS(2));
    }
    suelo_adc = suma_suelo / NUM_MUESTRAS;

    // Calcular % de Humedad limitando entre 0 y 100
    int calc_suelo = map(suelo_adc, adc_seco, adc_mojado, 0, 100);
    calc_suelo = constrain(calc_suelo, 0, 100);
    global_hum_suelo = calc_suelo;

    // Monitor Serie para el usuario
    Serial.printf(
        "[Sensors] Temp: %.1f°C | Hum Aire: %.1f%% | Suelo ADC: %d -> %d%%\n",
        global_temp, global_hum_aire, suelo_adc, global_hum_suelo);

    // Esperar hasta el próximo ciclo de medición del DHT22
    vTaskDelayUntil(&xLastWakeTime, dhtFrequency);
  }
}

// 2. CONTROL CLIMÁTICO (RELÉS)
void TaskControl(void *pvParameters) {
  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t ctrlFrequency =
      pdMS_TO_TICKS(5000); // Tomar decisiones cada 5 segundos

  // Histéresis (Banda muerta) para evitar "aleteo" de relés
  float hist_temp = 0.5; // +- 0.5°C
  int hist_hum = 3;      // +- 3% en humedad suelo/aire

  while (true) {
    // Si los sensores están arrojando 0 (ej. al bootear), evitamos tomar acción
    // incorrecta.
    if (global_temp == 0.0 && global_hum_aire == 0.0) {
      vTaskDelayUntil(&xLastWakeTime, ctrlFrequency);
      continue;
    }

    // === CALEFACCIÓN (Sube temperatura) ===
    if (global_temp < (setpoint_temp - hist_temp)) {
      digitalWrite(PIN_RELE_CALEF, HIGH); // Encender calefactor
    } else if (global_temp > setpoint_temp) {
      digitalWrite(PIN_RELE_CALEF, LOW); // Apagar calefactor
    }

    // === EXTRACTOR (Baja temperatura o deshumedece aire) ===
    // Enciende extractor si hace calor, o si hay demasiada humedad ambiente
    if (global_temp > (setpoint_temp + hist_temp) ||
        global_hum_aire > (setpoint_hum_aire + hist_hum)) {
      digitalWrite(PIN_RELE_EXTRAC, HIGH);
    }
    // Apaga solo si tanto temperatura como humedad están bajo el umbral
    else if (global_temp <= setpoint_temp &&
             global_hum_aire <= setpoint_hum_aire) {
      digitalWrite(PIN_RELE_EXTRAC, LOW);
    }

    // === RIEGO (Sube humedad de suelo) ===
    if (global_hum_suelo < (setpoint_hum_suelo - hist_hum)) {
      digitalWrite(PIN_RELE_RIEGO, HIGH);
    } else if (global_hum_suelo >= setpoint_hum_suelo) {
      digitalWrite(PIN_RELE_RIEGO, LOW);
    }

    // === LUZ (Podrías basarlo en reloj/RTC, por ahora lo dejamos estático o
    // manual futuro) ===
    // ...

    vTaskDelayUntil(&xLastWakeTime, ctrlFrequency);
  }
}

// 3. COMUNICACIONES Y PORTAL
void TaskComunicaciones(void *pvParameters) {
  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t xFrequency = pdMS_TO_TICKS(50);

  bool is_attempting_join = false;

  while (true) {
    if (isConfigMode) {
      dnsServer.processNextRequest();
      server.handleClient();

      if (testing_wifi && !is_attempting_join) {
        // EN ESP32: Para forzar un reintento limpio a la misma red después de
        // un fallo, necesitamos apagar la interfaz STA temporalmente y volver a
        // encenderla. Esto limpia la caché BSSID agresivamente sin tirar el
        // softAP.
        Serial.printf("Limpiando caché Wi-Fi y conectando a %s...\n",
                      test_ssid.c_str());

        WiFi.disconnect(true, true); // Desconectar y borrar config vieja
        vTaskDelay(pdMS_TO_TICKS(100));

        WiFi.mode(WIFI_AP); // Apagar STA por un instante
        vTaskDelay(pdMS_TO_TICKS(50));
        WiFi.mode(WIFI_AP_STA); // Volver a prender STA
        vTaskDelay(pdMS_TO_TICKS(50));

        WiFi.begin(test_ssid.c_str(), test_pwd.c_str());
        is_attempting_join = true;
      }

      if (is_attempting_join) {
        if (WiFi.status() == WL_CONNECTED) {
          Serial.println("¡Prueba Exitosa!");
          saveWiFiCredentials(test_ssid, test_pwd);
          wifi_test_result = 1;
          testing_wifi = false;
          is_attempting_join = false;
        } else if (millis() - startTestTime > 15000) {
          Serial.println("Prueba de Wi-Fi falló (Timeout / Mál password)");

          // CRÍTICO: disconnect(wificfg_ap_sta_off, erase_ap_sta_config)
          // usar disconnect(false, false) apaga solo STA conectada, sin borrar
          // memoria ni apagar el modo AP actual.
          WiFi.disconnect(false, false);
          vTaskDelay(pdMS_TO_TICKS(100));

          WiFi.mode(WIFI_AP_STA); // Asegurar que seguimos en AP+STA

          wifi_test_result = 2;
          testing_wifi = false;
          is_attempting_join = false;
        }
      }
    } else {
      // Manejar el servidor cliente normal acá
      server.handleClient();
    }

    vTaskDelayUntil(&xLastWakeTime, xFrequency);
  }
}
