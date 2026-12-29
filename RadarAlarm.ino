// --------------------------------------------------------------
// RadarAlarm
// nach einer Idee von Nick Kiprotich, see: https://www.instructables.com/Radar-Based-Home-Security-System-Using-RD-03D-and-
// bzw. https://www.hackster.io/tech_nickk/radar-based-home-security-system-using-rd-03d-and-esp32-c6-72fd6e
// korrigiert und verbessert von Hans Schneider
// V1.2, 20261229
// Board: DFRobot Beetle ESP32-C6
// Radar Module: RD-03D
// --------------------------------------------------------------

#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "RadarSensor.h"

// ---------------------------------------------------------------
// Verhalten nach dem Einschalten / nach einem Stromausfall
//   POWERON_DISARMED   : startet entschaerft (blaue LED)
//   POWERON_ARMED      : startet scharf
//   POWERON_LAST_STATE : startet im zuletzt gespeicherten Zustand
// In allen Faellen gilt: Ein Ziel, das beim Start schon im Bereich
// ist, loest keinen Alarm aus. Erst ein NEUES Betreten loest aus.
// ---------------------------------------------------------------
enum PowerOnMode { POWERON_DISARMED, POWERON_ARMED, POWERON_LAST_STATE };
const PowerOnMode powerOnMode = POWERON_LAST_STATE;   // <-- hier einstellen

Preferences prefs;

// WiFi credentials - Update these with your network details
const char* ssid = "YOUR SSID";
const char* password = "YOUR PASSWORD";

// Hardware pins
const int buzzerPin = 7;
const int ledPin = 15;    // Built-in LED (Beetle ESP32-C6: GPIO15)

// Radar-UART-Pins: hier an die tatsaechliche Verdrahtung anpassen.
// Radar-TX -> RADAR_RX_PIN, Radar-RX -> RADAR_TX_PIN
// Beetle ESP32-C6 Pads "RX"/"TX" = GPIO17/GPIO16 (wie im DFRobot-Projekt)
const int RADAR_RX_PIN = 17;
const int RADAR_TX_PIN = 16;
const int ledRPin = 21;   // Red LED
const int ledGPin = 22;   // Green LED
const int ledBPin = 23;   // Blue LED

// Ziel muss so lange weg sein, bevor ein neuer Alarm ausgeloest werden darf
// (verhindert Neuausloesung durch kurze Aussetzer des Radars)
const unsigned long targetClearDelay = 2000; // ms

// Radar sensor
RadarSensor radar(Serial1);

// Web server
WebServer server(80);

// System state variables
struct SystemConfig {
  bool armed = true;
  int detectionDistance = 1000;          // mm (1 meter default)
  unsigned long alarmDuration = 10000;   // ms (10 seconds default)
  bool alarmActive = false;
  unsigned long alarmStartTime = 0;
  bool systemEnabled = true;
};

SystemConfig config;
RadarTarget currentTarget;
bool targetDetected = false;
bool alarmLatched = false;          // Alarm fuer die aktuelle Erkennung bereits ausgeloest
unsigned long lastTargetSeen = 0;   // Zeitpunkt der letzten Erkennung
unsigned long lastBlinkTime = 0;
bool blinkState = false;

// Prototypen
void setupWebServer();
void handleAlarm();
void updateLEDs();
void updateBuzzer();
String getMainHTML();

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  // USB-CDC (ESP32-C3/C6/S3): nicht blockieren, wenn kein serieller Monitor offen ist
  Serial.setTxTimeoutMs(0);
#endif
  delay(1000);
  // Radar-UART: Puffer vergroessern und GENAU EINMAL mit festen Pins starten.
  // radar.begin() wird bewusst NICHT aufgerufen, weil es Serial1 ein zweites
  // Mal ohne Pin-Angabe starten wuerde.
  Serial1.setRxBufferSize(1024);
  Serial1.begin(256000, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);
  delay(500);

  // Initialize pins
  pinMode(buzzerPin, OUTPUT);
  pinMode(ledPin, OUTPUT);
  pinMode(ledRPin, OUTPUT);
  pinMode(ledGPin, OUTPUT);
  pinMode(ledBPin, OUTPUT);

  Serial.printf("Radar Sensor Started (RX=GPIO%d, TX=GPIO%d)\n", RADAR_RX_PIN, RADAR_TX_PIN);

  // Startzustand nach Stromausfall festlegen
  prefs.begin("radaralarm", false);
  switch (powerOnMode) {
    case POWERON_DISARMED:   config.armed = false; break;
    case POWERON_ARMED:      config.armed = true;  break;
    case POWERON_LAST_STATE: config.armed = prefs.getBool("armed", false); break;
  }
  config.alarmActive = false;
  // Sperre setzen: erst wenn der Bereich 2 s frei war, darf ein Alarm ausloesen
  alarmLatched = true;
  lastTargetSeen = millis();
  Serial.printf("Power-on: system %s\n", config.armed ? "ARMED" : "DISARMED");

  // Initialize WiFi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(1000);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Connected! IP address: ");
  Serial.println(WiFi.localIP());

  // Setup web server routes
  setupWebServer();
  server.begin();

  // Initial LED state
  updateLEDs();
}

void loop() {
  server.handleClient();

  // Handle radar updates
  if (radar.update()) {
    currentTarget = radar.getTarget();
    targetDetected = (currentTarget.distance > 0 &&
                      currentTarget.distance <= config.detectionDistance);

    // Nur bei Aenderung oder einmal pro Sekunde ausgeben (bremst sonst die Schleife)
    static bool lastPrinted = false;
    static unsigned long lastPrintTime = 0;
    if (targetDetected != lastPrinted || millis() - lastPrintTime >= 1000) {
      lastPrinted = targetDetected;
      lastPrintTime = millis();
      Serial.printf("Distance: %d mm, Angle: %d deg, Target: %s, armed=%d, alarm=%d, latched=%d\n",
                    (int)currentTarget.distance, (int)currentTarget.angle,
                    targetDetected ? "YES" : "NO",
                    config.armed, config.alarmActive, alarmLatched);
    }
  }

  // Handle alarm logic
  handleAlarm();

  // Update LEDs and buzzer
  updateLEDs();
  updateBuzzer();

  delay(20);
}

void handleAlarm() {
  unsigned long now = millis();

  if (targetDetected) {
    lastTargetSeen = now;
  } else if (alarmLatched && now - lastTargetSeen >= targetClearDelay) {
    // Ziel ist lange genug weg -> naechste Erkennung darf wieder Alarm ausloesen
    alarmLatched = false;
  }

  if (!config.systemEnabled || !config.armed) {
    config.alarmActive = false;
    return;
  }

  // Nur bei einer NEUEN Erkennung ausloesen, nicht erneut nach Stopp oder Timeout
  if (targetDetected && !config.alarmActive && !alarmLatched) {
    config.alarmActive = true;
    alarmLatched = true;
    config.alarmStartTime = now;
    lastBlinkTime = now;
    blinkState = true;
    Serial.println("ALARM TRIGGERED!");
  }

  if (config.alarmActive && now - config.alarmStartTime >= config.alarmDuration) {
    config.alarmActive = false;
    Serial.println("Alarm timeout - stopping");
  }
}

void setRGB(bool r, bool g, bool b) {
  digitalWrite(ledRPin, r ? HIGH : LOW);
  digitalWrite(ledGPin, g ? HIGH : LOW);
  digitalWrite(ledBPin, b ? HIGH : LOW);
}

void updateLEDs() {
  if (!config.systemEnabled) {
    setRGB(false, false, false);       // System disabled - all LEDs off
    return;
  }

  if (!config.armed) {
    setRGB(false, false, true);        // System disarmed - blue LED on
    return;
  }

  if (config.alarmActive) {
    // Alarm active - red LED blinks
    unsigned long currentTime = millis();
    if (currentTime - lastBlinkTime >= 250) {
      blinkState = !blinkState;
      lastBlinkTime = currentTime;
    }
    setRGB(blinkState, false, false);
  } else if (targetDetected) {
    setRGB(true, false, false);        // Target detected but not alarming - red LED solid
  } else {
    setRGB(false, true, false);        // Normal operation - green LED on
  }
}

void updateBuzzer() {
  if (config.alarmActive && config.systemEnabled) {
    // Buzzer blinks at same rate as red LED
    digitalWrite(buzzerPin, blinkState ? HIGH : LOW);
  } else {
    digitalWrite(buzzerPin, LOW);
  }
}

void setupWebServer() {
  // Serve main HTML page
  server.on("/", HTTP_GET, []() {
    server.send(200, "text/html", getMainHTML());
  });

  // API endpoints
  server.on("/api/status", HTTP_GET, handleGetStatus);
  server.on("/api/config", HTTP_POST, handleSetConfig);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  // HTTP_ANY: auch per Browser-Adresszeile testbar, z. B. /api/stop-alarm oder /api/arm?armed=0
  server.on("/api/arm", HTTP_ANY, handleArmDisarm);
  server.on("/api/stop-alarm", HTTP_ANY, handleStopAlarm);
  server.onNotFound([]() {
    Serial.printf("404: %s\n", server.uri().c_str());
    server.send(404, "application/json", "{\"error\":\"not found\"}");
  });
  server.on("/api/radar-data", HTTP_GET, handleGetRadarData);

  // Enable CORS
  server.enableCORS(true);
}

void handleGetStatus() {
  StaticJsonDocument<384> doc;
  doc["armed"] = config.armed;
  doc["alarmActive"] = config.alarmActive;
  doc["targetDetected"] = targetDetected;
  doc["systemEnabled"] = config.systemEnabled;
  doc["detectionDistance"] = config.detectionDistance;
  doc["alarmDuration"] = config.alarmDuration;
  doc["uptime"] = millis();

  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleGetConfig() {
  StaticJsonDocument<200> doc;
  doc["detectionDistance"] = config.detectionDistance;
  doc["alarmDuration"] = config.alarmDuration;
  doc["systemEnabled"] = config.systemEnabled;

  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

// Liest einen Parameter wahlweise als Formular-/URL-Parameter oder aus einem JSON-Body
bool readLongArg(const char* key, long &out) {
  if (server.hasArg(key)) {
    out = server.arg(key).toInt();
    return true;
  }
  if (server.hasArg("plain")) {
    StaticJsonDocument<256> doc;
    if (!deserializeJson(doc, server.arg("plain")) && !doc[key].isNull()) {
      if (doc[key].is<bool>()) out = doc[key].as<bool>() ? 1 : 0;
      else out = doc[key].as<long>();
      return true;
    }
  }
  return false;
}

bool readBoolArg(const char* key, bool &out) {
  if (server.hasArg(key)) {
    String v = server.arg(key);
    v.toLowerCase();
    out = (v == "1" || v == "true" || v == "on");
    return true;
  }
  long v;
  if (readLongArg(key, v)) {
    out = (v != 0);
    return true;
  }
  return false;
}

void handleSetConfig() {
  bool changed = false;
  long l;
  bool b;

  if (readLongArg("detectionDistance", l)) {
    config.detectionDistance = constrain(l, 100L, 8000L);
    changed = true;
  }
  if (readLongArg("alarmDuration", l)) {
    config.alarmDuration = (unsigned long)constrain(l, 1000L, 300000L);
    changed = true;
  }
  if (readBoolArg("systemEnabled", b)) {
    config.systemEnabled = b;
    changed = true;
  }

  if (!changed) {
    Serial.println("Config: no valid parameter received");
    server.send(400, "application/json", "{\"error\":\"No valid parameter\"}");
    return;
  }

  Serial.printf("Config: distance=%d mm, duration=%lu ms, enabled=%d\n",
                config.detectionDistance, config.alarmDuration, config.systemEnabled);
  server.send(200, "application/json", "{\"success\":true}");
}

void handleArmDisarm() {
  bool armed;
  if (!readBoolArg("armed", armed)) {
    Serial.println("Arm: missing parameter");
    server.send(400, "application/json", "{\"error\":\"Missing armed parameter\"}");
    return;
  }

  config.armed = armed;
  config.alarmActive = false;   // Stop any active alarm
  // Ist beim Scharfschalten schon jemand im Bereich, wird kein Alarm ausgeloest.
  // Erst wenn der Bereich 2 s frei war und dann wieder jemand eintritt.
  alarmLatched = targetDetected;
  if (targetDetected) lastTargetSeen = millis();

  if (powerOnMode == POWERON_LAST_STATE && prefs.getBool("armed", false) != config.armed) {
    prefs.putBool("armed", config.armed);   // nur bei Aenderung schreiben (Flash schonen)
  }
  Serial.printf("System %s via web\n", config.armed ? "ARMED" : "DISARMED");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleStopAlarm() {
  config.alarmActive = false;
  alarmLatched = true;          // Kein Neustart, solange das Ziel noch da ist
  lastTargetSeen = millis();
  digitalWrite(buzzerPin, LOW);
  Serial.println("Alarm stopped via web");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleGetRadarData() {
  StaticJsonDocument<200> doc;
  doc["distance"] = currentTarget.distance;
  doc["angle"] = currentTarget.angle;
  doc["x"] = currentTarget.x;
  doc["y"] = currentTarget.y;
  doc["speed"] = currentTarget.speed;
  doc["detected"] = targetDetected;

  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

String getMainHTML() {
  return R"rawstring(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Radar Security System</title>
    <style>
        * { margin: 0; padding: 0; box-sizing: border-box; }
        body {
            font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif;
            background: linear-gradient(135deg, #1e3c72, #2a5298);
            color: white;
            min-height: 100vh;
            padding: 20px;
        }
        .container {
            max-width: 1200px;
            margin: 0 auto;
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 20px;
            height: calc(100vh - 40px);
        }
        .panel {
            background: rgba(255,255,255,0.1);
            backdrop-filter: blur(10px);
            border-radius: 15px;
            padding: 20px;
            border: 1px solid rgba(255,255,255,0.2);
        }
        .radar-panel {
            display: flex;
            flex-direction: column;
            align-items: center;
        }
        .status {
            text-align: center;
            margin-bottom: 20px;
        }
        .status h1 {
            font-size: 2.5em;
            margin-bottom: 10px;
            text-shadow: 2px 2px 4px rgba(0,0,0,0.3);
        }
        .status-indicator {
            display: inline-block;
            width: 20px;
            height: 20px;
            border-radius: 50%;
            margin-left: 10px;
            animation: pulse 2s infinite;
        }
        .armed { background: #4CAF50; }
        .disarmed { background: #FF9800; }
        .alarm { background: #F44336; animation: blink 0.5s infinite; }
        @keyframes pulse { 0%, 100% { opacity: 1; } 50% { opacity: 0.5; } }
        @keyframes blink { 0%, 100% { opacity: 1; } 50% { opacity: 0; } }

        .radar-display {
            width: 400px;
            height: 400px;
            position: relative;
            margin: 20px 0;
        }
        .radar-svg {
            width: 100%;
            height: 100%;
            background: radial-gradient(circle, rgba(0,255,0,0.1) 0%, rgba(0,100,0,0.05) 100%);
            border-radius: 50%;
            border: 2px solid #00ff00;
        }
        .controls {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 15px;
            margin-top: 20px;
        }
        .control-group {
            background: rgba(255,255,255,0.05);
            padding: 15px;
            border-radius: 10px;
        }
        .control-group label {
            display: block;
            margin-bottom: 5px;
            font-weight: bold;
        }
        .control-group input, .control-group select {
            width: 100%;
            padding: 8px;
            border: none;
            border-radius: 5px;
            background: rgba(255,255,255,0.1);
            color: white;
            margin-bottom: 10px;
        }
        .control-group input::placeholder {
            color: rgba(255,255,255,0.7);
        }
        .btn {
            padding: 12px 24px;
            border: none;
            border-radius: 8px;
            cursor: pointer;
            font-weight: bold;
            text-transform: uppercase;
            transition: all 0.3s ease;
            margin: 5px;
        }
        .btn-primary { background: #2196F3; color: white; }
        .btn-success { background: #4CAF50; color: white; }
        .btn-danger { background: #F44336; color: white; }
        .btn-warning { background: #FF9800; color: white; }
        .btn:hover { transform: translateY(-2px); box-shadow: 0 4px 12px rgba(0,0,0,0.3); }
        .info-grid {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 10px;
            margin-top: 20px;
        }
        .info-item {
            background: rgba(255,255,255,0.05);
            padding: 10px;
            border-radius: 8px;
            text-align: center;
        }
        .info-item .label { font-size: 0.9em; opacity: 0.8; }
        .info-item .value { font-size: 1.2em; font-weight: bold; margin-top: 5px; }
        @media (max-width: 768px) {
            .container { grid-template-columns: 1fr; }
            .radar-display { width: 300px; height: 300px; }
        }
    </style>
</head>
<body>
    <div class="container">
        <div class="panel">
            <div class="status">
                <h1>Radar Security <span id="statusIndicator" class="status-indicator armed"></span></h1>
                <p id="statusText">System Armed</p>
            </div>

            <div class="controls">
                <div class="control-group">
                    <label>Detection Distance (mm)</label>
                    <input type="number" id="detectionDistance" value="1000" min="100" max="8000">
                    <button class="btn btn-primary" onclick="updateConfig()">Update</button>
                </div>

                <div class="control-group">
                    <label>Alarm Duration (seconds)</label>
                    <input type="number" id="alarmDuration" value="10" min="1" max="300">
                    <button class="btn btn-primary" onclick="updateConfig()">Update</button>
                </div>

                <div class="control-group">
                    <label>System Control</label>
                    <button class="btn btn-success" id="armBtn" onclick="armSystem()">ARM</button>
                    <button class="btn btn-warning" id="disarmBtn" onclick="disarmSystem()">DISARM</button>
                </div>

                <div class="control-group">
                    <label>Alarm Control</label>
                    <button class="btn btn-danger" onclick="stopAlarm()">STOP ALARM</button>
                    <button class="btn btn-primary" onclick="toggleSystem()">ENABLE/DISABLE</button>
                </div>
            </div>

            <div class="info-grid">
                <div class="info-item">
                    <div class="label">Distance</div>
                    <div class="value" id="targetDistance">-- mm</div>
                </div>
                <div class="info-item">
                    <div class="label">Angle</div>
                    <div class="value" id="targetAngle">--deg</div>
                </div>
                <div class="info-item">
                    <div class="label">Speed</div>
                    <div class="value" id="targetSpeed">-- cm/s</div>
                </div>
                <div class="info-item">
                    <div class="label">Status</div>
                    <div class="value" id="detectionStatus">Clear</div>
                </div>
            </div>
        </div>

        <div class="panel radar-panel">
            <h2>Radar Display</h2>
            <div class="radar-display">
                <svg class="radar-svg" viewBox="0 0 400 400">
                    <defs>
                        <pattern id="radarGrid" width="40" height="40" patternUnits="userSpaceOnUse">
                            <path d="M 40 0 L 0 0 0 40" fill="none" stroke="rgba(0,255,0,0.2)" stroke-width="1"/>
                        </pattern>
                    </defs>
                    <rect width="400" height="400" fill="url(#radarGrid)"/>

                    <circle cx="200" cy="400" r="50" fill="none" stroke="rgba(0,255,0,0.3)" stroke-width="1"/>
                    <circle cx="200" cy="400" r="100" fill="none" stroke="rgba(0,255,0,0.3)" stroke-width="1"/>
                    <circle cx="200" cy="400" r="150" fill="none" stroke="rgba(0,255,0,0.3)" stroke-width="1"/>
                    <circle cx="200" cy="400" r="200" fill="none" stroke="rgba(0,255,0,0.3)" stroke-width="1"/>

                    <path d="M 27 273 A 200 200 0 0 1 373 273" fill="none" stroke="#00ff00" stroke-width="2"/>

                    <line x1="200" y1="400" x2="200" y2="200" stroke="rgba(0,255,0,0.5)" stroke-width="1"/>
                    <line x1="200" y1="400" x2="27" y2="273" stroke="rgba(0,255,0,0.5)" stroke-width="1"/>
                    <line x1="200" y1="400" x2="373" y2="273" stroke="rgba(0,255,0,0.5)" stroke-width="1"/>

                    <circle id="targetDot" cx="200" cy="400" r="0" fill="#ff0000" stroke="#ffffff" stroke-width="2" opacity="0">
                        <animate attributeName="r" values="5;8;5" dur="1s" repeatCount="indefinite"/>
                    </circle>

                    <line id="radarSweep" x1="200" y1="400" x2="200" y2="200" stroke="#00ff00" stroke-width="2" opacity="0.7">
                        <animateTransform attributeName="transform" attributeType="XML" type="rotate"
                                        values="240 200 400;340 200 400;440 200 400" dur="3s" repeatCount="indefinite"/>
                    </line>
                </svg>
            </div>

            <div style="text-align: center; margin-top: 10px;">
                <small>Detection Range: 8m | Field of View: 120deg </small>
            </div>
        </div>
    </div>

    <script>
        let systemConfig = {
            armed: true,
            systemEnabled: true,
            detectionDistance: 1000,
            alarmDuration: 10000
        };

        // Felder, die der Nutzer gerade bearbeitet, werden nicht vom Server ueberschrieben
        const dirty = { detectionDistance: false, alarmDuration: false };
        ['detectionDistance', 'alarmDuration'].forEach(id => {
            document.getElementById(id).addEventListener('input', () => { dirty[id] = true; });
        });

        function syncField(id, value) {
            const el = document.getElementById(id);
            if (dirty[id] || document.activeElement === el) return;
            if (String(el.value) !== String(value)) el.value = value;
        }

        function updateStatus() {
            fetch('/api/status')
                .then(response => response.json())
                .then(data => {
                    const indicator = document.getElementById('statusIndicator');
                    const statusText = document.getElementById('statusText');

                    if (!data.systemEnabled) {
                        indicator.className = 'status-indicator disarmed';
                        statusText.textContent = 'System Disabled';
                    } else if (data.alarmActive) {
                        indicator.className = 'status-indicator alarm';
                        statusText.textContent = 'ALARM ACTIVE!';
                    } else if (data.armed) {
                        indicator.className = 'status-indicator armed';
                        statusText.textContent = data.targetDetected ? 'System Armed - Target present' : 'System Armed';
                    } else {
                        indicator.className = 'status-indicator disarmed';
                        statusText.textContent = 'System Disarmed';
                    }

                    // Werte vom ESP in die Eingabefelder uebernehmen (Sync zwischen Geraeten)
                    syncField('detectionDistance', data.detectionDistance);
                    syncField('alarmDuration', Math.round(data.alarmDuration / 1000));

                    systemConfig = data;
                })
                .catch(err => {
                    // Sichtbar machen, wenn der ESP nicht (rechtzeitig) antwortet
                    document.getElementById('statusIndicator').className = 'status-indicator alarm';
                    document.getElementById('statusText').textContent = 'No connection to ESP (' + err.message + ')';
                });
        }

        function updateRadarData() {
            fetch('/api/radar-data')
                .then(response => response.json())
                .then(data => {
                    document.getElementById('targetDistance').textContent = data.distance + ' mm';
                    document.getElementById('targetAngle').textContent = data.angle + '°';
                    document.getElementById('targetSpeed').textContent = data.speed + ' cm/s';
                    document.getElementById('detectionStatus').textContent = data.detected ? 'TARGET' : 'Clear';

                    updateRadarDisplay(data);
                })
                .catch(err => {
                    document.getElementById('detectionStatus').textContent = 'no data';
                });
        }

        function updateRadarDisplay(data) {
            const targetDot = document.getElementById('targetDot');

            if (data.detected && data.distance > 0) {
                const maxDistance = 8000;
                const radarRadius = 200;
                const scale = radarRadius / maxDistance;

                const angleRad = (data.angle) * Math.PI / 180;
                const distance = Math.min(data.distance, maxDistance);
                const x = 200 + (distance * scale * Math.sin(angleRad));
                const y = 400 - (distance * scale * Math.cos(angleRad));

                targetDot.setAttribute('cx', x);
                targetDot.setAttribute('cy', y);
                targetDot.style.opacity = '1';
            } else {
                targetDot.style.opacity = '0';
            }
        }

        function post(url, params) {
            return fetch(url, {
                method: 'POST',
                body: new URLSearchParams(params || {})
            })
            .then(r => {
                if (!r.ok) throw new Error('HTTP ' + r.status);
                return r.json();
            })
            .then(data => { updateStatus(); return data; })
            .catch(err => {
                alert('Command failed: ' + url + ' (' + err.message + ')');
                throw err;
            });
        }

        function updateConfig() {
            const distance = parseInt(document.getElementById('detectionDistance').value, 10);
            const seconds = parseInt(document.getElementById('alarmDuration').value, 10);

            if (isNaN(distance) || isNaN(seconds)) {
                alert('Please enter valid numbers.');
                return;
            }

            post('/api/config', {
                detectionDistance: distance,
                alarmDuration: seconds * 1000
            }).then(data => {
                if (data.success) {
                    dirty.detectionDistance = false;
                    dirty.alarmDuration = false;
                    document.activeElement && document.activeElement.blur();
                    alert('Configuration updated successfully!');
                }
            }).catch(() => {});
        }

        function armSystem()    { post('/api/arm', { armed: 1 }).catch(() => {}); }
        function disarmSystem() { post('/api/arm', { armed: 0 }).catch(() => {}); }
        function stopAlarm()    { post('/api/stop-alarm').catch(() => {}); }
        function toggleSystem() { post('/api/config', { systemEnabled: systemConfig.systemEnabled ? 0 : 1 }).catch(() => {}); }

        setInterval(() => {
            updateStatus();
            updateRadarData();
        }, 500);

        updateStatus();
        updateRadarData();
    </script>
</body>
</html>
)rawstring";
}
