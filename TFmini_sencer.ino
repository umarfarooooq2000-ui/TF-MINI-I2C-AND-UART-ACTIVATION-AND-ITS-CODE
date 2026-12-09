#include <WiFi.h>
#include <WebServer.h>
#include <HardwareSerial.h>
#include <Preferences.h>

HardwareSerial TF_A(1);
HardwareSerial TF_B(2);
WebServer server(80);
Preferences preferences;

// Sensor A: sensor TXD -> GPIO16 (RX), sensor RXD -> GPIO17 (TX)
const int A_RX = 16;
const int A_TX = 17;

// Sensor B: sensor TXD -> GPIO4 (RX), sensor RXD -> GPIO5 (TX)
const int B_RX = 4;
const int B_TX = 5;

const char* AP_SSID = "TFmini-ESP32";
const char* AP_PASSWORD = "tfmini123";

int rangeA = 100;
int rangeB = 100;

String cmdAIn = "*A#";
String cmdAOut = "*a#";
String cmdBIn = "*B#";
String cmdBOut = "*b#";

String lastCommandA = "--";
String lastCommandB = "--";

const unsigned long DEBOUNCE_MS = 200;
const unsigned long SENSOR_TIMEOUT_MS = 500;

// Web UI IP
IPAddress localIP(192, 168, 10, 1);
IPAddress gateway(192, 168, 10, 1);
IPAddress subnet(255, 255, 255, 0);

struct Sensor {
  uint8_t frame[9];
  uint8_t pos = 0;

  int distance = 0;
  unsigned long lastReadingMs = 0;
  unsigned long detectionCount = 0;

  bool present = false;
  bool candidate = false;
  bool initialized = false;
  unsigned long candidateSinceMs = 0;
};

Sensor sensorA;
Sensor sensorB;

const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>TFmini Plus Monitor</title>

  <style>
    * { box-sizing: border-box; }

    body {
      font-family: Arial, sans-serif;
      max-width: 760px;
      margin: 16px auto;
      padding: 0 8px;
      background: #f1f5f9;
      color: #172033;
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 8px;
    }

    h1, body > .hint, #tools {
      grid-column: 1 / -1;
    }

    h1 {
      font-size: 20px;
      margin: 2px 0;
    }

    body > .hint { margin: 0 0 2px; }

    .card {
      min-width: 0;
      background: #fff;
      border: 1px solid #e2e8f0;
      border-radius: 10px;
      padding: 9px;
      box-shadow: 0 3px 10px #0f172a12;
    }

    .card h2 {
      font-size: 16px;
      margin: 0 0 6px;
      color: #155eef;
    }

    .value {
      font-size: 21px;
      font-weight: bold;
      margin: 3px 0;
    }

    .card p {
      margin: 4px 0;
      font-size: 12px;
      overflow-wrap: anywhere;
    }

    .status { font-weight: bold; }

    .command {
      display: inline-block;
      padding: 2px 5px;
      border-radius: 5px;
      background: #eef4ff;
      color: #174ea6;
      font-family: monospace;
      font-size: 13px;
      overflow-wrap: anywhere;
    }

    label {
      display: block;
      margin: 6px 0;
      font-size: 11px;
      font-weight: 600;
    }

    input {
      display: block;
      width: 100%;
      min-width: 0;
      margin-top: 3px;
      padding: 6px;
      border: 1px solid #cbd5e1;
      border-radius: 6px;
      font-size: 12px;
    }

    button {
      border: 0;
      border-radius: 6px;
      background: #155eef;
      color: white;
      font-size: 12px;
      font-weight: bold;
      cursor: pointer;
    }

    .applyButton {
      width: 100%;
      margin-top: 2px;
      padding: 7px 4px;
    }

    #tools {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 8px;
      margin: 0;
    }

    #message {
      margin: 0;
      color: #526078;
      font-size: 12px;
      overflow-wrap: anywhere;
    }

    #resetButton {
      flex: 0 0 auto;
      padding: 8px 12px;
      background: #c62828;
    }
  </style>
</head>

<body>
  <h1>TFmini Plus Monitor</h1>
  <p class="hint">Set detection range and commands, then press Apply.</p>

  <div class="card">
    <h2>Sensor A</h2>
    <div class="value"><span id="distA">--</span> cm</div>
    <p>Status: <span class="status" id="stateA">--</span></p>
    <p>Detection count: <b id="countA">0</b></p>
    <p>Last command: <span class="command" id="lastA">--</span></p>

    <label>Detection range (cm)
      <input id="rangeA" type="number" min="1" max="1200" value="100">
    </label>

    <label>Object detected command
      <input id="inA" type="text" maxlength="32" value="*A#">
    </label>

    <label>Object leaves command
      <input id="outA" type="text" maxlength="32" value="*a#">
    </label>

    <button class="applyButton" onclick="applySettings('A')">
      Apply A
    </button>
  </div>

  <div class="card">
    <h2>Sensor B</h2>
    <div class="value"><span id="distB">--</span> cm</div>
    <p>Status: <span class="status" id="stateB">--</span></p>
    <p>Detection count: <b id="countB">0</b></p>
    <p>Last command: <span class="command" id="lastB">--</span></p>

    <label>Detection range (cm)
      <input id="rangeB" type="number" min="1" max="1200" value="100">
    </label>

    <label>Object detected command
      <input id="inB" type="text" maxlength="32" value="*B#">
    </label>

    <label>Object leaves command
      <input id="outB" type="text" maxlength="32" value="*b#">
    </label>

    <button class="applyButton" onclick="applySettings('B')">
      Apply B
    </button>
  </div>

  <div id="tools">
    <p id="message"></p>
    <button id="resetButton" onclick="resetCounts()">Reset Counts</button>
  </div>

<script>
let settingsLoaded = false;

async function refreshStatus() {
  try {
    const response = await fetch('/status');
    const d = await response.json();

    document.getElementById('distA').textContent =
      d.distanceA >= 0 ? d.distanceA : '--';
    document.getElementById('distB').textContent =
      d.distanceB >= 0 ? d.distanceB : '--';

    document.getElementById('stateA').textContent =
      d.presentA ? 'DETECTED' : 'CLEAR';
    document.getElementById('stateB').textContent =
      d.presentB ? 'DETECTED' : 'CLEAR';

    document.getElementById('countA').textContent = d.countA;
    document.getElementById('countB').textContent = d.countB;
    document.getElementById('lastA').textContent = d.lastA;
    document.getElementById('lastB').textContent = d.lastB;

    // Load saved settings once, without overwriting edits during polling
    if (!settingsLoaded) {
      document.getElementById('rangeA').value = d.rangeA;
      document.getElementById('rangeB').value = d.rangeB;
      document.getElementById('inA').value = d.inA;
      document.getElementById('outA').value = d.outA;
      document.getElementById('inB').value = d.inB;
      document.getElementById('outB').value = d.outB;
      settingsLoaded = true;
    }
  } catch (e) {
    document.getElementById('message').textContent =
      'Cannot connect to ESP32.';
  }
}

async function applySettings(sensor) {
  const range = document.getElementById('range' + sensor).value;
  const incoming = document.getElementById('in' + sensor).value;
  const outgoing = document.getElementById('out' + sensor).value;

  if (!Number.isInteger(Number(range)) ||
      Number(range) < 1 || Number(range) > 1200) {
    document.getElementById('message').textContent =
      'Range must be between 1 and 1200 cm.';
    return;
  }

  if (!incoming || !outgoing ||
      incoming.length > 32 || outgoing.length > 32) {
    document.getElementById('message').textContent =
      'Enter both commands (maximum 32 characters each).';
    return;
  }

  try {
    const url = '/set?sensor=' + sensor +
      '&range=' + encodeURIComponent(range) +
      '&incoming=' + encodeURIComponent(incoming) +
      '&outgoing=' + encodeURIComponent(outgoing);

    const response = await fetch(url);
    document.getElementById('message').textContent =
      await response.text();

    refreshStatus();
  } catch (e) {
    document.getElementById('message').textContent =
      'Could not apply settings.';
  }
}

async function resetCounts() {
  if (!confirm('Reset both detection counts to zero?')) return;

  try {
    const response = await fetch('/resetCounts', { method: 'POST' });
    document.getElementById('message').textContent =
      await response.text();
    await refreshStatus();
  } catch (e) {
    document.getElementById('message').textContent =
      'Could not reset counts.';
  }
}

setInterval(refreshStatus, 500);
refreshStatus();
</script>
</body>
</html>
)rawliteral";

String jsonEscape(const String &input) {
  String output;

  for (unsigned int i = 0; i < input.length(); i++) {
    char c = input[i];

    if (c == '"' || c == '\\') {
      output += '\\';
    }

    if (c >= 32) {
      output += c;
    }
  }

  return output;
}

void readSensor(HardwareSerial &port, Sensor &s) {
  while (port.available()) {
    uint8_t b = port.read();

    if (s.pos == 0 && b != 0x59) {
      continue;
    }

    if (s.pos == 1 && b != 0x59) {
      s.pos = 0;
      continue;
    }

    s.frame[s.pos++] = b;

    if (s.pos == 9) {
      s.pos = 0;

      uint8_t checksum = 0;
      for (int i = 0; i < 8; i++) {
        checksum += s.frame[i];
      }

      if (checksum == s.frame[8]) {
        s.distance = s.frame[2] | (s.frame[3] << 8);
        s.lastReadingMs = millis();
      }
    }
  }
}

void updatePresence(
  Sensor &s,
  int rangeCm,
  const String &incomingCmd,
  const String &outgoingCmd,
  String &lastCommand,
  const char* countKey
) {
  unsigned long now = millis();

  bool readingFresh =
    (now - s.lastReadingMs) <= SENSOR_TIMEOUT_MS;

  bool detected =
    readingFresh &&
    s.distance > 0 &&
    s.distance <= rangeCm;

  if (!s.initialized || detected != s.candidate) {
    s.candidate = detected;
    s.candidateSinceMs = now;
  }

  if (!s.initialized ||
      (s.candidate != s.present &&
       now - s.candidateSinceMs >= DEBOUNCE_MS)) {
    s.present = s.candidate;
    s.initialized = true;

    if (s.present) {
      s.detectionCount++;
      preferences.putULong(countKey, s.detectionCount);
    }

    lastCommand = s.present ? incomingCmd : outgoingCmd;
    Serial.println(lastCommand);
  }
}

void sendStatus() {
  unsigned long now = millis();

  int distanceA =
    (now - sensorA.lastReadingMs <= SENSOR_TIMEOUT_MS)
      ? sensorA.distance : -1;

  int distanceB =
    (now - sensorB.lastReadingMs <= SENSOR_TIMEOUT_MS)
      ? sensorB.distance : -1;

  String json = "{";
  json += "\"distanceA\":" + String(distanceA) + ",";
  json += "\"distanceB\":" + String(distanceB) + ",";
  json += "\"rangeA\":" + String(rangeA) + ",";
  json += "\"rangeB\":" + String(rangeB) + ",";
  json += "\"countA\":" + String(sensorA.detectionCount) + ",";
  json += "\"countB\":" + String(sensorB.detectionCount) + ",";
  json += "\"presentA\":";
  json += (sensorA.present ? "true" : "false");
  json += ",";
  json += "\"presentB\":";
  json += (sensorB.present ? "true" : "false");
  json += ",";
  json += "\"inA\":\"" + jsonEscape(cmdAIn) + "\",";
  json += "\"outA\":\"" + jsonEscape(cmdAOut) + "\",";
  json += "\"inB\":\"" + jsonEscape(cmdBIn) + "\",";
  json += "\"outB\":\"" + jsonEscape(cmdBOut) + "\",";
  json += "\"lastA\":\"" + jsonEscape(lastCommandA) + "\",";
  json += "\"lastB\":\"" + jsonEscape(lastCommandB) + "\"";
  json += "}";

  server.send(200, "application/json", json);
}

void handleSetSettings() {
  if (!server.hasArg("sensor") ||
      !server.hasArg("range") ||
      !server.hasArg("incoming") ||
      !server.hasArg("outgoing")) {
    server.send(400, "text/plain", "Missing settings.");
    return;
  }

  int newRange = server.arg("range").toInt();
  String incoming = server.arg("incoming");
  String outgoing = server.arg("outgoing");
  String which = server.arg("sensor");

  if (newRange < 1 || newRange > 1200) {
    server.send(400, "text/plain",
                "Range must be between 1 and 1200 cm.");
    return;
  }

  if (incoming.length() == 0 || outgoing.length() == 0 ||
      incoming.length() > 32 || outgoing.length() > 32) {
    server.send(400, "text/plain",
                "Commands must be 1 to 32 characters long.");
    return;
  }

  if (which == "A") {
    rangeA = newRange;
    cmdAIn = incoming;
    cmdAOut = outgoing;

    preferences.putInt("rangeA", rangeA);
    preferences.putString("cmdAIn", cmdAIn);
    preferences.putString("cmdAOut", cmdAOut);

    server.send(200, "text/plain", "Sensor A settings saved.");
  } else if (which == "B") {
    rangeB = newRange;
    cmdBIn = incoming;
    cmdBOut = outgoing;

    preferences.putInt("rangeB", rangeB);
    preferences.putString("cmdBIn", cmdBIn);
    preferences.putString("cmdBOut", cmdBOut);

    server.send(200, "text/plain", "Sensor B settings saved.");
  } else {
    server.send(400, "text/plain", "Sensor must be A or B.");
  }
}

void handleResetCounts() {
  sensorA.detectionCount = 0;
  sensorB.detectionCount = 0;

  preferences.putULong("countA", 0);
  preferences.putULong("countB", 0);

  server.send(200, "text/plain",
              "Both detection counts reset to zero.");
}

void setup() {
  Serial.begin(9600);  // Serial Monitor baud rate

  // Open permanent storage
  preferences.begin("tfmini", false);

  // Load saved values; use defaults if not saved yet
  rangeA = preferences.getInt("rangeA", 100);
  rangeB = preferences.getInt("rangeB", 100);

  cmdAIn = preferences.getString("cmdAIn", "*A#");
  cmdAOut = preferences.getString("cmdAOut", "*a#");
  cmdBIn = preferences.getString("cmdBIn", "*B#");
  cmdBOut = preferences.getString("cmdBOut", "*b#");

  sensorA.detectionCount = preferences.getULong("countA", 0);
  sensorB.detectionCount = preferences.getULong("countB", 0);

  // TFmini Plus UART baud rate
  TF_A.begin(115200, SERIAL_8N1, A_RX, A_TX);
  TF_B.begin(115200, SERIAL_8N1, B_RX, B_TX);

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(localIP, gateway, subnet);
  WiFi.softAP(AP_SSID, AP_PASSWORD);

  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", PAGE);
  });

  server.on("/status", HTTP_GET, sendStatus);
  server.on("/set", HTTP_GET, handleSetSettings);
  server.on("/resetCounts", HTTP_POST, handleResetCounts);

  server.begin();

  Serial.println("Wi-Fi: TFmini-ESP32");
  Serial.println("Password: tfmini123");
  Serial.println("Web UI: http://192.168.10.1");
}

void loop() {
  server.handleClient();

  readSensor(TF_A, sensorA);
  readSensor(TF_B, sensorB);

  updatePresence(
    sensorA, rangeA, cmdAIn, cmdAOut, lastCommandA, "countA"
  );

  updatePresence(
    sensorB, rangeB, cmdBIn, cmdBOut, lastCommandB, "countB"
  );
}