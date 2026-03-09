#ifndef DASHBOARD_HTML_H
#define DASHBOARD_HTML_H

const char *dashboard_html = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
    <title>Dashboard Invernadero</title>
    <script src="https://cdn.jsdelivr.net/npm/chart.js"></script>
    <style>
        :root {
            --bg-color: #121212;
            --surface-color: #1e1e1e;
            --primary-color: #00ADB5;
            --text-color: #ffffff;
            --text-muted: #aaaaaa;
            --card-temp: #ff5722;
            --card-hum-aire: #03a9f4;
            --card-hum-suelo: #8bc34a;
        }
        body {
            font-family: 'Segoe UI', Roboto, Helvetica, Arial, sans-serif;
            background-color: var(--bg-color);
            color: var(--text-color);
            margin: 0;
            padding: 1rem;
            display: flex;
            flex-direction: column;
            align-items: center;
            min-height: 100vh;
            box-sizing: border-box;
        }
        header {
            text-align: center;
            margin-bottom: 2rem;
            width: 100%;
            max-width: 800px;
        }
        h1 {
            color: var(--primary-color);
            margin: 0 0 0.5rem 0;
            font-weight: 300;
        }
        .status {
            color: var(--text-muted);
            font-size: 0.9rem;
            display: flex;
            align-items: center;
            justify-content: center;
            gap: 8px;
        }
        .dot {
            height: 8px;
            width: 8px;
            background-color: var(--primary-color);
            border-radius: 50%;
            display: inline-block;
            box-shadow: 0 0 8px var(--primary-color);
        }
        .dashboard-grid {
            display: grid;
            grid-template-columns: repeat(3, 1fr);
            gap: 1.5rem;
            width: 100%;
            max-width: 800px;
        }
        .card {
            background-color: var(--surface-color);
            border-radius: 16px;
            padding: 1.5rem 1rem;
            text-align: center;
            box-shadow: 0 8px 16px rgba(0,0,0,0.3);
            position: relative;
            overflow: hidden;
            transition: transform 0.3s ease;
        }
        .card:hover {
            transform: translateY(-5px);
        }
        /* Top border color for cards */
        .card::before {
            content: '';
            position: absolute;
            top: 0;
            left: 0;
            width: 100%;
            height: 6px;
        }
        .card.temp::before { background-color: var(--card-temp); }
        .card.hum-aire::before { background-color: var(--card-hum-aire); }
        .card.hum-suelo::before { background-color: var(--card-hum-suelo); }
        
        .card-icon {
            font-size: 2rem;
            margin-bottom: 0.5rem;
        }
        .card-title {
            font-size: 0.9rem;
            color: var(--text-muted);
            margin-bottom: 0.5rem;
            letter-spacing: 0.5px;
            white-space: nowrap;
        }
        .card-value {
            font-size: 2.2rem;
            font-weight: bold;
            display: flex;
            align-items: baseline;
            justify-content: center;
        }
        .unit {
            font-size: 1rem;
            color: var(--text-muted);
            margin-left: 2px;
            font-weight: normal;
        }
        
        /* Media Query para forzar todo en una fila pequeña en móviles */
        @media (max-width: 600px) {
            .dashboard-grid {
                gap: 0.5rem; /* Menos espacio entre tarjetas para que entren */
            }
            .card {
                padding: 1rem 0.5rem; /* Menos padding interno */
                border-radius: 12px;
            }
            .card-icon {
                font-size: 1.5rem;
            }
            .card-title {
                font-size: 0.65rem; /* Letra bien chiquita para que entre H. Suelo */
            }
            .card-value {
                font-size: 1.4rem; /* Número más compacto */
            }
            .unit {
                font-size: 0.75rem;
            }
        }

        /* GRÁFICOS */
        .charts-container {
            display: grid;
            grid-template-columns: 1fr;
            gap: 1.5rem;
            width: 100%;
            max-width: 800px;
            margin-top: 2rem;
        }
        .chart-card {
            background-color: var(--surface-color);
            border-radius: 16px;
            padding: 1rem;
            box-shadow: 0 8px 16px rgba(0,0,0,0.3);
            height: 300px; 
            position: relative;
        }

        /* Loading skeleton */
        .skeleton {
            background: linear-gradient(-90deg, #2c2c2c 0%, #3a3a3a 50%, #2c2c2c 100%);
            background-size: 400% 400%;
            animation: pulse 1.2s ease-in-out infinite;
            border-radius: 8px;
            color: transparent;
        }
        @keyframes pulse {
            0% { background-position: 0% 0%; }
            100% { background-position: -135% 0%; }
        }
        /* Last update footer */
        footer {
            margin-top: auto;
            padding-top: 1.5rem;
            color: var(--text-muted);
            font-size: 0.8rem;
            text-align: center;
        }
        .error-msg {
            color: #f44336;
            margin-top: 1rem;
            font-weight: bold;
            display: none;
        }
    </style>
</head>
<body>

    <header>
        <h1>🌱 Invernadero</h1>
        <div class="status">
            <span class="dot" id="con-dot"></span>
            <span id="con-status">En vivo</span>
        </div>
    </header>

    <div class="dashboard-grid">
        <!-- Tarjeta de Temperatura -->
        <div class="card temp">
            <div class="card-icon">🌡️</div>
            <div class="card-title">Temperatura</div>
            <div class="card-value">
                <span id="val-temp" class="skeleton">00.0</span>
                <span class="unit">°C</span>
            </div>
        </div>

        <!-- Tarjeta de Humedad Ambiente -->
        <div class="card hum-aire">
            <div class="card-icon">☁️</div>
            <div class="card-title" style="font-size: clamp(0.85rem, 3vw, 1.25rem); letter-spacing: 0;">Humedad de Aire</div>
            <div class="card-value">
                <span id="val-hum-aire" class="skeleton">00.0</span>
                <span class="unit">%</span>
            </div>
        </div>

        <!-- Tarjeta de Humedad Suelo -->
        <div class="card hum-suelo">
            <div class="card-icon">💦</div>
            <div class="card-title" style="font-size: clamp(0.85rem, 3vw, 1.25rem); letter-spacing: 0;">Humedad de Suelo</div>
            <div class="card-value">
                <span id="val-hum-suelo" class="skeleton">000</span>
                <span class="unit">%</span>
            </div>
        </div>
    </div>

    <!-- Contenedor de Históricos 24hs -->
    <div class="charts-container">
        <!-- Gráfico de Aire (Temp y Hum Aire) -->
        <div class="chart-card">
            <canvas id="chartAire"></canvas>
        </div>

        <!-- Gráfico de Suelo (Hum Suelo) -->
        <div class="chart-card">
            <canvas id="chartSuelo"></canvas>
        </div>
    </div>

    <div id="error-banner" class="error-msg">⚠️ Pérdida de conexión con el Invernadero</div>

    <footer>
        Actualizado: <span id="last-update">Buscando datos...</span>
    </footer>

    <script>
        // Variables globales para Chart.js
        let chartAire = null;
        let chartSuelo = null;

        // Tema Base Oscuro para Chart.js
        Chart.defaults.color = '#aaaaaa';
        Chart.defaults.borderColor = 'rgba(255, 255, 255, 0.1)';

        // Formatear Timestamp de segundos UNIX a Hora amigable
        function formatTime(unixSecs) {
            const d = new Date(unixSecs * 1000);
            return d.toLocaleTimeString([], {hour: '2-digit', minute:'2-digit'});
        }

        // Cargar Histórico y Dibujar Gráficos
        async function initCharts() {
            try {
                const response = await fetch('/api/history');
                if (!response.ok) throw new Error('Error cargando historial');
                const data = await response.json();

                let labels = [];
                let tempDatos = [];
                let humAireDatos = [];
                let humSueloDatos = [];

                // Si aún no hay histórico (ESP32 recién prendido), dibujamos un gráfico vacío con ejes.
                if (data.length === 0) {
                    labels = ['Esperando datos...'];
                    tempDatos = [0];
                    humAireDatos = [0];
                    humSueloDatos = [0];
                } else {
                    labels = data.map(d => formatTime(d.t));
                    tempDatos = data.map(d => d.tmp);
                    humAireDatos = data.map(d => d.ha);
                    humSueloDatos = data.map(d => d.hs);
                }

                // --- Gráfico 1: Temperatura y Humedad Ambiente ---
                const ctxAire = document.getElementById('chartAire').getContext('2d');
                chartAire = new Chart(ctxAire, {
                    type: 'line',
                    data: {
                        labels: labels,
                        datasets: [
                            {
                                label: 'Temperatura (°C)',
                                data: tempDatos,
                                borderColor: 'var(--card-temp)',
                                backgroundColor: 'rgba(255, 87, 34, 0.1)',
                                borderWidth: 2,
                                yAxisID: 'y',
                                tension: 0.3,
                                fill: true,
                                pointRadius: 0
                            },
                            {
                                label: 'Hum. Aire (%)',
                                data: humAireDatos,
                                borderColor: 'var(--card-hum-aire)',
                                backgroundColor: 'rgba(3, 169, 244, 0.1)',
                                borderWidth: 2,
                                yAxisID: 'y1',
                                tension: 0.3,
                                fill: true,
                                pointRadius: 0
                            }
                        ]
                    },
                    options: {
                        responsive: true,
                        maintainAspectRatio: false,
                        interaction: { mode: 'index', intersect: false },
                        plugins: {
                            title: { display: true, text: 'Clima General (Últimas 24hs)' }
                        },
                        scales: {
                            x: { ticks: { maxTicksLimit: 12 } },
                            y: {
                                type: 'linear', display: true, position: 'left',
                                title: { display: true, text: '°C' }
                            },
                            y1: {
                                type: 'linear', display: true, position: 'right',
                                title: { display: true, text: '%' },
                                grid: { drawOnChartArea: false } 
                            }
                        }
                    }
                });

                // --- Gráfico 2: Humedad de Suelo ---
                const ctxSuelo = document.getElementById('chartSuelo').getContext('2d');
                chartSuelo = new Chart(ctxSuelo, {
                    type: 'line',
                    data: {
                        labels: labels,
                        datasets: [
                            {
                                label: 'Hum. Suelo (%)',
                                data: humSueloDatos,
                                borderColor: 'var(--card-hum-suelo)',
                                backgroundColor: 'rgba(139, 195, 74, 0.2)',
                                borderWidth: 2,
                                tension: 0.4,
                                fill: true,
                                pointRadius: 0
                            }
                        ]
                    },
                    options: {
                        responsive: true,
                        maintainAspectRatio: false,
                        interaction: { mode: 'index', intersect: false },
                        plugins: {
                            title: { display: true, text: 'Humedad de Suelo (Últimas 24hs)' },
                            legend: { display: false } // Solo hay una línea
                        },
                        scales: {
                            x: { ticks: { maxTicksLimit: 12 } },
                            y: {
                                type: 'linear',
                                min: 0, max: 100,
                                title: { display: true, text: '%' }
                            }
                        }
                    }
                });

            } catch (err) {
                console.error('Error init charts:', err);
            }
        }

        // Función principal para pedir datos (Actualización Rápida)
        async function fetchSensorData() {
            try {
                // Hacemos petición GET al ESP32
                const response = await fetch('/api/data');
                if (!response.ok) throw new Error('Network response was not ok');
                
                const data = await response.json();
                
                // Actualizamos Temperatura
                const tempEl = document.getElementById('val-temp');
                tempEl.textContent = data.temp.toFixed(1);
                tempEl.classList.remove('skeleton');
                
                // Actualizamos Humedad Aire
                const humAireEl = document.getElementById('val-hum-aire');
                humAireEl.textContent = data.hum_aire.toFixed(1);
                humAireEl.classList.remove('skeleton');
                
                // Actualizamos Humedad Suelo
                const humSueloEl = document.getElementById('val-hum-suelo');
                humSueloEl.textContent = data.hum_suelo;
                humSueloEl.classList.remove('skeleton');
                
                // Efectos visuales de éxito
                document.getElementById('error-banner').style.display = 'none';
                document.getElementById('con-dot').style.backgroundColor = 'var(--primary-color)';
                document.getElementById('con-dot').style.boxShadow = '0 0 8px var(--primary-color)';
                
                // Hora local formato HH:MM:SS
                const now = new Date();
                document.getElementById('last-update').textContent = now.toLocaleTimeString([], {hour: '2-digit', minute:'2-digit', second:'2-digit'});

                // Si el gráfico está mostrando "Esperando datos...", reintentar cargar
                if (chartAire && chartAire.data.labels[0] === 'Esperando datos...') {
                    // Limpiamos los gráficos viejos antes de recargar
                    chartAire.destroy();
                    chartSuelo.destroy();
                    initCharts();
                }

            } catch (error) {
                console.error('Error fetching data:', error);
                
                // Si falla mostramos error y pintamos el led rojo
                document.getElementById('error-banner').style.display = 'block';
                document.getElementById('con-dot').style.backgroundColor = '#f44336';
                document.getElementById('con-dot').style.boxShadow = '0 0 8px #f44336';
                
                // Volvemos a poner estado de "cargando" si deseado
                // document.getElementById('val-temp').classList.add('skeleton');
            }
        }

        // Ejecutar primera vez inmediatamente
        fetchSensorData();
        initCharts(); // Iniciar también los gráficos históricos al cargar la web

        // Configurar el ciclo exactamente cada 9 segundos (9000 ms)
        setInterval(fetchSensorData, 9000);
        
        // Refrescar los gráficos enteros leyendo la DB cada 5 minutos
        setInterval(initCharts, 300000);
    </script>
</body>
</html>
)rawliteral";

#endif // DASHBOARD_HTML_H
