#ifndef WIFI_HTML_H
#define WIFI_HTML_H

const char *captive_html = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
    <title>Configuración Wi-Fi Invernadero</title>
    <style>
        :root {
            --bg-color: #121212;
            --surface-color: #1e1e1e;
            --primary-color: #00ADB5;
            --text-color: #ffffff;
            --text-muted: #aaaaaa;
            --border-color: #333333;
            --error-color: #f44336;
            --success-color: #4CAF50;
        }
        body {
            font-family: 'Segoe UI', Roboto, Helvetica, Arial, sans-serif;
            background-color: var(--bg-color);
            color: var(--text-color);
            display: flex;
            justify-content: center;
            align-items: center;
            min-height: 100vh;
            margin: 0;
            padding: 1rem;
            box-sizing: border-box;
        }
        .container {
            background-color: var(--surface-color);
            padding: 2rem;
            border-radius: 12px;
            box-shadow: 0 8px 16px rgba(0,0,0,0.5);
            width: 100%;
            max-width: 400px;
            box-sizing: border-box;
        }
        h2 { margin-top: 0; color: var(--primary-color); text-align: center; }
        .form-group { margin-bottom: 1.5rem; }
        label { display: block; margin-bottom: 0.5rem; font-weight: bold; }
        select, input[type="password"], input[type="text"] {
            width: 100%;
            padding: 0.75rem;
            border: 1px solid var(--border-color);
            background-color: #2c2c2c;
            color: white;
            border-radius: 6px;
            box-sizing: border-box;
            font-size: 1rem;
        }
        select:focus, input:focus {
            outline: none;
            border-color: var(--primary-color);
            box-shadow: 0 0 5px rgba(0, 173, 181, 0.5);
        }
        .pwd-container {
            position: relative;
            display: flex;
            align-items: center;
        }
        .pwd-container input { padding-right: 45px; }
        .toggle-btn {
            position: absolute;
            right: 10px;
            background: none;
            border: none;
            color: var(--text-muted);
            cursor: pointer;
            font-size: 1.2rem;
            padding: 0;
        }
        button[type="submit"], #scan-btn {
            width: 100%;
            padding: 0.85rem;
            background-color: var(--primary-color);
            color: #121212;
            border: none;
            border-radius: 6px;
            font-size: 1rem;
            font-weight: bold;
            cursor: pointer;
            transition: background-color 0.2s;
        }
        button[type="submit"]:hover, #scan-btn:hover { background-color: #00878e; color: white;}
        button[type="submit"]:disabled, #scan-btn:disabled { background-color: #555; color: #888; cursor: not-allowed; }
        .loader {
            border: 3px solid #f3f3f3;
            border-top: 3px solid var(--primary-color);
            border-radius: 50%;
            width: 16px;
            height: 16px;
            animation: spin 1s linear infinite;
            display: inline-block;
            vertical-align: middle;
            margin-right: 8px;
        }
        @keyframes spin { 0% { transform: rotate(0deg); } 100% { transform: rotate(360deg); } }
        .hidden { display: none !important; }
        #status-msg { margin-top: 1rem; text-align: center; font-weight: bold; padding: 10px; border-radius: 5px; }
        .error { background: rgba(244, 67, 54, 0.1); color: var(--error-color); border: 1px solid var(--error-color); }
        .success { background: rgba(0, 173, 181, 0.1); color: var(--primary-color); border: 1px solid var(--primary-color); }
        .ip-link {
            display: inline-block;
            margin-top: 10px;
            padding: 10px 15px;
            background-color: var(--success-color);
            color: white !important;
            text-decoration: none;
            border-radius: 5px;
            font-size: 1.2rem;
            font-weight: bold;
        }
    </style>
</head>
<body>
    <div class="container">
        <h2>🌱 Invernadero OS</h2>
        <p style="text-align: center; color: var(--text-muted); margin-bottom: 1.5rem;">Configuración Wi-Fi (ESP32-C3)</p>
        
        <div class="form-group" id="scan-container">
            <button type="button" id="scan-btn" onclick="scanNetworks()">Escanear Redes Wi-Fi</button>
        </div>

        <form id="wifi-form" onsubmit="saveConfig(event)" class="hidden">
            <div class="form-group">
                <label for="ssid">Red Wi-Fi (SSID)</label>
                <select id="ssid" name="ssid" required>
                    <option value="" disabled selected>Selecciona una red...</option>
                </select>
            </div>
            
            <div class="form-group">
                <label for="password">Contraseña</label>
                <div class="pwd-container">
                    <input type="password" id="password" name="password" placeholder="Tu contraseña Wi-Fi">
                    <button type="button" class="toggle-btn" onclick="togglePwd()" title="Mostrar/Ocultar" tabindex="-1">👁️</button>
                </div>
            </div>
            
            <button type="submit" id="submit-btn" style="margin-top: 10px;">Guardar y Conectar</button>
        </form>
        <div id="status-msg" class="hidden"></div>
    </div>

    <script>
        let checkInterval;

        function togglePwd() {
            const pwdInput = document.getElementById('password');
            const btn = document.querySelector('.toggle-btn');
            if (pwdInput.type === 'password') {
                pwdInput.type = 'text';
                btn.textContent = '🙈';
            } else {
                pwdInput.type = 'password';
                btn.textContent = '👁️';
            }
        }

        async function scanNetworks() {
            const scanBtn = document.getElementById('scan-btn');
            const form = document.getElementById('wifi-form');
            const select = document.getElementById('ssid');
            const status = document.getElementById('status-msg');
            
            scanBtn.disabled = true;
            scanBtn.innerHTML = '<span class="loader"></span> Escaneando...';
            status.classList.add('hidden');
            
            try {
                const response = await fetch('/scan');
                if (!response.ok) throw new Error('Error al escanear');
                const networks = await response.json();
                
                select.innerHTML = '<option value="" disabled selected>Selecciona una red...</option>';
                if(networks.length === 0) {
                    select.innerHTML += '<option value="" disabled>No se encontraron redes</option>';
                    showStatus("No se detectaron redes. Intenta acercarte al router.", "error");
                } else {
                    networks.forEach(net => {
                        const option = document.createElement('option');
                        option.value = net.ssid;
                        let signal = " (Débil)";
                        if(net.rssi > -60) signal = " (Excelente)";
                        else if(net.rssi > -75) signal = " (Buena)";
                        else if(net.rssi > -85) signal = " (Regular)";
                        option.textContent = net.ssid + signal;
                        select.appendChild(option);
                    });
                }
                
                form.classList.remove('hidden');
                scanBtn.innerHTML = 'Volver a escanear';
            } catch (error) {
                console.error(error);
                showStatus("Hubo un error al escanear redes. Reintenta.", "error");
                scanBtn.innerHTML = 'Escanear Redes Wi-Fi';
            } finally {
                scanBtn.disabled = false;
            }
        }

        async function saveConfig(e) {
            e.preventDefault();
            const ssid = document.getElementById('ssid').value;
            const password = document.getElementById('password').value;
            const btn = document.getElementById('submit-btn');
            const scanBtn = document.getElementById('scan-btn');
            
            if(!ssid) {
                showStatus("Por favor selecciona una red válida.", "error");
                return;
            }
            
            btn.disabled = true;
            scanBtn.disabled = true;
            btn.innerHTML = '<span class="loader"></span> Conectando...';
            showStatus("Probando conexión a " + ssid + ". Espera por favor...", "success");
            
            try {
                const formData = new URLSearchParams();
                formData.append('ssid', ssid);
                formData.append('password', password);
                
                const response = await fetch('/save', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
                    body: formData.toString()
                });
                
                if(response.ok) {
                    startPollingStatus();
                } else {
                    throw new Error("Respuesta inválida");
                }
            } catch (error) {
                showStatus("Error al enviar credenciales.", "error");
                resetButtons();
            }
        }

        function startPollingStatus() {
            clearInterval(checkInterval);
            checkInterval = setInterval(async () => {
                try {
                    const res = await fetch('/status');
                    if(res.ok) {
                        const data = await res.json();
                        if(data.status === 'connected') {
                            clearInterval(checkInterval);
                            showStatus("¡Conectado exitosamente!<br>La IP del Invernadero es:<br><a href='http://" + data.ip + "' class='ip-link'>" + data.ip + "</a><br><small style='color:var(--text-color);display:block;margin-top:10px;'>Conecta tu celular a tu red Wi-Fi normal y haz clic en la IP.</small>", "success");
                            document.getElementById('wifi-form').classList.add('hidden');
                            document.getElementById('scan-container').classList.add('hidden');
                        } else if(data.status === 'failed') {
                            clearInterval(checkInterval);
                            showStatus("⚠️ Falló la conexión. Contraseña incorrecta o señal muy débil.", "error");
                            resetButtons();
                        }
                        // if status == 'connecting', do nothing, just keep waiting
                    }
                } catch(e) {
                    console.log("Esperando estado...");
                }
            }, 2000);
        }

        function showStatus(htmlMsg, className) {
            const status = document.getElementById('status-msg');
            status.innerHTML = htmlMsg;
            status.className = className;
        }

        function resetButtons() {
            const btn = document.getElementById('submit-btn');
            const scanBtn = document.getElementById('scan-btn');
            btn.disabled = false;
            scanBtn.disabled = false;
            btn.innerHTML = 'Guardar y Conectar';
        }
    </script>
</body>
</html>
)rawliteral";

#endif // WIFI_HTML_H
