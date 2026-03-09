#include "dashboard_html.h"
#include "wifi_html.h"
#include <DHT.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <time.h>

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

// ==========================================
// ESTRUCTURA DE DATOS HISTÓRICOS (BINARIO)
// ==========================================
// Tamaño total: 4 + 4 + 4 + 4 = 16 bytes por registro
// 1440 registros (24hs) = ~23 KB. Extremadamente eficiente.
struct SensorRecord {
  uint32_t timestamp;
  float temp;
  float hum_aire;
  float hum_suelo; // float para alineación
};

const char *LOG_FILE = "/history.dat";
const int MAX_RECORDS = 1440; // 24 horas a 1 muestra por minuto

// Handles de Tareas (FreeRTOS)
TaskHandle_t TaskCommsHandle = NULL;
TaskHandle_t TaskSensoresHandle = NULL;
TaskHandle_t TaskControlHandle = NULL;
TaskHandle_t TaskLoggerHandle = NULL;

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
void TaskLogger(void *pvParameters);

// ==========================================
// HELPERS HISTÓRICOS Y NTP
// ==========================================
void initLittleFS() {
  if (!LittleFS.begin(true)) {
    Serial.println("Error montando LittleFS");
    return;
  }
  Serial.println("LittleFS montado correctamente.");
}

void syncTime() { // Configurar NTP: UTC-3 (Argentina/Uruguay/etc) o Ajustable
  configTime(-3 * 3600, 0, "pool.ntp.org", "time.nist.gov");
  Serial.println("Solicitando hora por NTP...");
}

// ==========================================
// SETUP PRINCIPAL
// ==========================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n--- INVERNADERO OS (ESP32-C3) ---");

  initHardware();
  initLittleFS();
  loadWiFiCredentials();

  if (currentSSID == "" || !connectToWiFi()) {
    startCaptivePortal();
  } else {
    Serial.println("Conexión inicial exitosa. Iniciando modo normal...");
    // Al conectar directo sin portal, nos aseguramos de apagar el AP por ahorro
    // de batería y limpieza
    WiFi.mode(WIFI_STA);

    // Sincronizar Reloj de Internet (NTP)
    syncTime();

    // Levantamos el servidor web con las rutas del dashboard
    setupRouting();
    server.begin();
  }

  // === CREACIÓN DE TAREAS FreeRTOS ===

  // 1. Tarea de Sensores (Prioridad Media: 2)
  xTaskCreate(TaskSensores, "TaskSensores", 4096, NULL, 2, &TaskSensoresHandle);

  // 2. Tarea de Control de Relés (Prioridad Alta: 3)
  xTaskCreate(TaskControl, "TaskControl", 4096, NULL, 3, &TaskControlHandle);

  // 3. Tarea de Comunicaciones (Prioridad Baja: 1, nunca bloquea a los relés)
  xTaskCreate(TaskComunicaciones, "TaskComms", 4096, NULL, 1, &TaskCommsHandle);

  // 4. Tarea de Logging en Flash (Prioridad Mínima: 0, 1 vez por minuto)
  xTaskCreate(TaskLogger, "TaskLogger", 4096, NULL, 0, &TaskLoggerHandle);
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
  // --- Rutas del Dashboard Principal ---
  server.on("/", HTTP_GET, []() {
    if (isConfigMode) {
      server.send(200, "text/html", captive_html);
    } else {
      server.send(200, "text/html", dashboard_html);
    }
  });

  // API JSON para el Dashboard (cada 9 seg)
  server.on("/api/data", HTTP_GET, []() {
    String jsonStr = "{\"temp\":" + String(global_temp) +
                     ",\"hum_aire\":" + String(global_hum_aire) +
                     ",\"hum_suelo\":" + String(global_hum_suelo) + "}";
    server.send(200, "application/json", jsonStr);
  });

  // API BINARIA -> JSON para el Gráfico (Histórico de 24hs)
  server.on("/api/history", HTTP_GET, []() {
    if (!LittleFS.exists(LOG_FILE)) {
      server.send(200, "application/json", "[]");
      return;
    }

    File file = LittleFS.open(LOG_FILE, "r");
    if (!file) {
      server.send(500, "text/plain", "Error abriendo archivo histórico");
      return;
    }

    size_t fileSize = file.size();
    int numRecords = fileSize / sizeof(SensorRecord);

    // Crear JSON Array largo enviando chunk por chunk para no matar la RAM del
    // ESP32
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");
    server.sendContent("[");

    SensorRecord rec;
    bool first = true;
    for (int i = 0; i < numRecords; i++) {
      file.read((uint8_t *)&rec, sizeof(SensorRecord));
      // Validar data sana
      if (rec.timestamp > 1600000000) { // Timestamp lógico (año 2020+)
        if (!first)
          server.sendContent(",");
        String entry = "{\"t\":" + String(rec.timestamp) +
                       ",\"tmp\":" + String(rec.temp, 1) +
                       ",\"ha\":" + String(rec.hum_aire, 1) +
                       ",\"hs\":" + String(rec.hum_suelo, 1) + "}";
        server.sendContent(entry);
        first = false;
      }
    }
    server.sendContent("]");
    server.sendContent(
        ""); // IMPRESCINDIBLE PARA CERRAR LA CONEXIÓN HTTP CHUNKED EN ESP32
    file.close();
  });

  // --- Rutas del Portal Cautivo ---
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

          // CRÍTICO: El cliente web está esperando el estado "Connected" de
          // /status Si apagamos el AP de inmediato, el cliente (teléfono)
          // perderá la conexión antes de ver el mensaje bonito de éxito. En la
          // v2 podríamos poner un temporizador, pero por ahora dejaremos que el
          // AP se mantenga unos segundos.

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

      // Auto-apagar Portal Cautivo luego de notificar al usuario
      // Si nos conectamos con éxito, esperamos que hayan pasado 10 segundos
      // desde el inicio del test para asegurarnos que la UI del celular ya
      // hizo la petición fetch("/status") y vio el cartel verde de "Conectado"
      if (wifi_test_result == 1 && (millis() - startTestTime > 12000)) {
        Serial.println("Apagando Portal Cautivo (AP) permanente para ahorro de "
                       "energía...");
        dnsServer.stop();    // Matar servidor DNS
        WiFi.mode(WIFI_STA); // Esto apaga el AP mágicamente
        isConfigMode =
            false; // El dashboard en / empezará a funcionar en la IP LAN
        wifi_test_result = 0; // reset status

        // Sincronizar NTP en cuanto el portal se apaga y el STA queda vivo
        syncTime();
      }

    } else {
      // Manejar el servidor cliente normal acá
      server.handleClient();
    }

    vTaskDelayUntil(&xLastWakeTime, xFrequency);
  }
}

// 4. LOGGING HISTÓRICO (LITTLEFS)
void TaskLogger(void *pvParameters) {
  // Esperar 30 segundos iniciales para dar tiempo a conectar a internet y tener
  // IP (NTP)
  vTaskDelay(pdMS_TO_TICKS(30000));

  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t logFrequency = pdMS_TO_TICKS(60000); // 1 MINUTO EXACTO

  while (true) {
    // Solo guardar historial si no estamos en portal cautivo y ya hay lecturas
    if (!isConfigMode && global_temp != 0.0) {

      time_t now;
      time(&now); // Obtener época UNIX (segundos desde 1970)

      // Si NTP todavía no sincronizó (fecha muy vieja, ej. año 1970),
      // inventamos una fecha base (Año 2024 + segundos encendido) para que el
      // gráfico no se rompa
      if (now < 1600000000) {
        now = 1704067200 + (millis() / 1000);
      }

      SensorRecord rec;
      rec.timestamp = now;
      rec.temp = global_temp;
      rec.hum_aire = global_hum_aire;
      rec.hum_suelo = (float)global_hum_suelo;

      // Abrir archivo en modo append ("a")
      File file = LittleFS.open(LOG_FILE, "a");
      if (file) {
        file.write((uint8_t *)&rec, sizeof(SensorRecord));
        file.close();
        Serial.printf("[Logger] Dato guardado. Timestamp UTC: %lu. Archivo "
                      "tamaño: %u bytes\n",
                      (unsigned long)now, LittleFS.open(LOG_FILE, "r").size());
      }

      // Rotación de Archivo (Buffer Circular Pobre)
      // Se ejecuta una vez al día aprox
      File fSize = LittleFS.open(LOG_FILE, "r");
      if (fSize && fSize.size() > (MAX_RECORDS * sizeof(SensorRecord))) {
        fSize.close();
        Serial.println(
            "[Logger] Archivo excedió límite 24hs. Rotando memoria flash...");
        // Como borrar el inicio de un archivo es difícil, en ESP el truco más
        // rápido y que produce el menor wear-leveling (desgaste) es leer la
        // SEGUNDA mitad copiarla a un dummy, borrar original, y renombrar
        // dummy.

        File origin = LittleFS.open(LOG_FILE, "r");
        File dummy = LittleFS.open("/dummy.dat", "w");

        // Mantendremos solo las últimas 12 horas (720 records) cuando
        // superemos las 24.
        int recordsToKeep = 720;
        origin.seek((MAX_RECORDS - recordsToKeep) * sizeof(SensorRecord));

        SensorRecord tempRec;
        for (int i = 0; i < recordsToKeep; i++) {
          if (origin.read((uint8_t *)&tempRec, sizeof(SensorRecord))) {
            dummy.write((uint8_t *)&tempRec, sizeof(SensorRecord));
          }
        }
        origin.close();
        dummy.close();

        LittleFS.remove(LOG_FILE);
        LittleFS.rename("/dummy.dat", LOG_FILE);
      } else if (fSize) {
        fSize.close();
      }
    }

    vTaskDelayUntil(&xLastWakeTime, logFrequency);
  }
}
