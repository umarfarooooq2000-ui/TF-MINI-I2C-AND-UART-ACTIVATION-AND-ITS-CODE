/*
 * ======================================================================================
 * ACTIVATION 02: 8x TFmini Plus I2C CONTROLLER — FAST + UART WAPAS (REVERT) VERSION
 * BOARD: ESP32 Dev Module (Uses ONLY built-in <Wire.h> — Zero extra libraries!)
 * ======================================================================================
 * NAYA COMMAND: UART <1-8>  -> Sensor ko wapas UART mode mein le jayega (I2C se UART)
 *   Example: UART 1  (Sensor 1 jo 0x10 par hai, usko UART mode mein wapas lao)
 *
 * SENSOR KO WAPAS UART MEIN LANE KA TAREEKA:
 *   1. Sensor abhi I2C mode mein hai, isliye usko I2C pins par lagao:
 *        Red -> VIN (5V) | Black -> GND | White -> D21 (SDA) | Green -> D22 (SCL)
 *   2. Serial Monitor (9600 baud, New Line) mein type karo:  UART 1
 *   3. Code I2C par ye command bhejega: 5A 05 0A 00 69 (UART mode) + 5A 04 11 6F (Save)
 *   4. SUCCESS aayega -> sensor ki power 2 sec band karke on karo (power cycle)
 *   5. Ab sensor UART mode mein hai! Ab usko UART pins par lagao:
 *        Red -> VIN | Black -> GND | Green -> D16 | White -> D17
 *      Aur RS485 board ya direct UART se use karo.
 *
 * DOHRA COMMAND (pehle jaisa hi):
 *   - SET <1-8>   -> UART se I2C mode + address do (0x10..0x17)
 *   - UART <1-8>  -> I2C se wapas UART mode mein lao (NAYA!)
 *   - SCAN        -> Kaunsa sensor I2C par connected hai, distance dikhao
 *
 * FAST RESPONSE (pehle jaisa hi):
 *   - Enter trigger 1st reading par hi (*A# turant)
 *   - I2C speed 400kHz, loop mein koi delay nahi, 3-sec rescan hata diya
 *   - Exit confirm 350ms, 5 sec break har sensor ke liye alag
 *
 * WIRING:
 *   I2C mode ke liye: White->D21, Green->D22 (+ 4.7k D21->3.3V, D22->3.3V)
 *   UART mode ke liye: Green->D16, White->D17
 *   Power: Red->VIN/5V, Black->GND (8 sensor ke liye 5V 3A adapter)
 */

#include <Wire.h>

#define NUM_SENSORS        8
#define I2C_SDA_PIN        21        // White wire (SDA) -> D21
#define I2C_SCL_PIN        22        // Green wire (SCL) -> D22
#define UART_RX_PROG       16        // Programming ke liye (SET 1..8)
#define UART_TX_PROG       17        // Programming ke liye (SET 1..8)
#define ONBOARD_LED        2

// Zone & Timing Settings — FAST VERSION
#define MAX_DIST_CM        120
#define ENTER_HITS         1
#define EXIT_CONFIRM_MS    350
#define BREAK_TIME_MS      5000

const uint8_t SENSOR_ADDR[NUM_SENSORS] = {
  0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17
};

const char* CMD_IN[NUM_SENSORS]  = { "*A#", "*B#", "*C#", "*D#", "*E#", "*F#", "*G#", "*H#" };
const char* CMD_OUT[NUM_SENSORS] = { "A",   "B",   "C",   "D",   "E",   "F",   "G",   "H"   };

enum SensorState { READY, ACTIVE_IN_RANGE, BREAK_5_SEC };

struct ZoneTracker {
  bool online;
  SensorState state;
  int enterHits;
  unsigned long lastSeenMs;
  unsigned long breakStartMs;
};

ZoneTracker zones[NUM_SENSORS];
HardwareSerial progSerial(2);
String cmdBuf = "";

// ======================== 1. I2C READ TFMINI PLUS ========================

bool readTFMiniI2C(uint8_t addr, uint16_t &distCm, uint16_t &strength) {
  Wire.beginTransmission(addr);
  Wire.write(0x5A);
  Wire.write(0x05);
  Wire.write(0x00);
  Wire.write(0x01);
  Wire.write(0x60);
  if (Wire.endTransmission() != 0) return false;

  delayMicroseconds(1500);

  if (Wire.requestFrom(addr, (uint8_t)9) != 9) return false;

  uint8_t b[9];
  for (int i = 0; i < 9; i++) b[i] = Wire.read();

  if (b[0] != 0x59 || b[1] != 0x59) return false;

  uint8_t sum = 0;
  for (int i = 0; i < 8; i++) sum += b[i];
  if (sum != b[8]) return false;

  distCm   = b[2] | (b[3] << 8);
  strength = b[4] | (b[5] << 8);
  return true;
}

void refreshOnlineSensors(bool printReport) {
  if (printReport) Serial.println("\n--- I2C SENSOR SCAN (SDA=D21, SCL=D22) ---");
  for (int i = 0; i < NUM_SENSORS; i++) {
    Wire.beginTransmission(SENSOR_ADDR[i]);
    bool found = (Wire.endTransmission() == 0);
    zones[i].online = found;

    if (printReport) {
      Serial.print("Sensor ");
      Serial.print(i + 1);
      Serial.print(" (0x");
      Serial.print(SENSOR_ADDR[i], HEX);
      Serial.print("): ");
      if (found) {
        uint16_t d = 0, s = 0;
        readTFMiniI2C(SENSOR_ADDR[i], d, s);
        Serial.print("CONNECTED | Dist = ");
        Serial.print(d);
        Serial.println(" cm");
      } else {
        Serial.println("Not Connected");
      }
    }
  }
  if (printReport) Serial.println("------------------------------------------\n");
}

// ======================== 2. I2C ACTIVATOR & ADDRESS SETTER ========================

bool checkUARTAlive(long baud, int rxPin, int txPin) {
  progSerial.end();
  delay(30);
  progSerial.begin(baud, SERIAL_8N1, rxPin, txPin);
  unsigned long t0 = millis();
  while (millis() - t0 < 350) {
    if (progSerial.available() >= 9) {
      if (progSerial.read() == 0x59 && progSerial.peek() == 0x59) return true;
    }
  }
  return false;
}

void programSensorToI2C(int sensorNumber) {
  uint8_t newAddr = SENSOR_ADDR[sensorNumber - 1];
  uint8_t addrChecksum = (uint8_t)(0x5A + 0x05 + 0x0B + newAddr);

  Serial.print("\n[PROGRAMMER] Setting up Sensor #");
  Serial.print(sensorNumber);
  Serial.print(" -> Target I2C Address: 0x");
  Serial.println(newAddr, HEX);

  bool uartFound = checkUARTAlive(115200, UART_RX_PROG, UART_TX_PROG) ||
                   checkUARTAlive(115200, UART_TX_PROG, UART_RX_PROG) ||
                   checkUARTAlive(9600,   UART_RX_PROG, UART_TX_PROG) ||
                   checkUARTAlive(9600,   UART_TX_PROG, UART_RX_PROG);

  if (uartFound) {
    uint8_t cmdSetAddr[5] = { 0x5A, 0x05, 0x0B, newAddr, addrChecksum };
    progSerial.write(cmdSetAddr, 5);
    progSerial.flush();
    delay(150);

    uint8_t cmdSetI2C[5] = { 0x5A, 0x05, 0x0A, 0x01, 0x6A };
    progSerial.write(cmdSetI2C, 5);
    progSerial.flush();
    delay(150);

    uint8_t cmdSave[4] = { 0x5A, 0x04, 0x11, 0x6F };
    progSerial.write(cmdSave, 4);
    progSerial.flush();
    delay(250);

    progSerial.end();
    Serial.println("SUCCESS (via UART)! I2C Mode Activated + Address Saved!");
    Serial.println("NEXT STEP: Unplug sensor 5V power for 2 sec, then connect White->D21(SDA) & Green->D22(SCL)!");
    return;
  }

  Wire.beginTransmission(0x10);
  if (Wire.endTransmission() == 0) {
    Wire.beginTransmission(0x10);
    Wire.write(0x5A); Wire.write(0x05); Wire.write(0x0B);
    Wire.write(newAddr); Wire.write(addrChecksum);
    Wire.endTransmission();
    delay(150);

    Wire.beginTransmission(newAddr);
    Wire.write(0x5A); Wire.write(0x04); Wire.write(0x11); Wire.write(0x6F);
    Wire.endTransmission();

    Wire.beginTransmission(0x10);
    Wire.write(0x5A); Wire.write(0x04); Wire.write(0x11); Wire.write(0x6F);
    Wire.endTransmission();
    delay(250);

    Serial.println("SUCCESS (via I2C)! Address updated from 0x10 & Saved! Unplug 5V for 2 sec to reboot.");
    return;
  }

  Serial.println("ERROR: Sensor nahi mila! Naye sensor ka Green->D16, White->D17, Red->VIN, Black->GND lagayein.");
}

// ======================== 3. WAPAS UART MODE MEIN LAO (REVERT) ========================

void programSensorToUART(int sensorNumber) {
  uint8_t addr = SENSOR_ADDR[sensorNumber - 1];

  Serial.print("\n[REVERT] Sensor #");
  Serial.print(sensorNumber);
  Serial.print(" (0x");
  Serial.print(addr, HEX);
  Serial.println(") ko wapas UART mode mein la raha hoon...");

  // Pehle check karo sensor I2C par hai ya nahi
  Wire.beginTransmission(addr);
  bool found = (Wire.endTransmission() == 0);

  if (!found) {
    Serial.println("ERROR: Sensor I2C par nahi mila!");
    Serial.println("Sensor ko I2C pins par lagao: White->D21, Green->D22, Red->VIN, Black->GND");
    Serial.println("Phir dobara 'UART 1' type karo.");
    return;
  }

  // 1. Switch to UART Mode: 5A 05 0A 00 69  (0x00 = UART, checksum 0x69)
  Wire.beginTransmission(addr);
  Wire.write(0x5A);
  Wire.write(0x05);
  Wire.write(0x0A);
  Wire.write(0x00);
  Wire.write(0x69);
  Wire.endTransmission();
  delay(150);

  // 2. Save Settings: 5A 04 11 6F
  Wire.beginTransmission(addr);
  Wire.write(0x5A);
  Wire.write(0x04);
  Wire.write(0x11);
  Wire.write(0x6F);
  Wire.endTransmission();
  delay(250);

  zones[sensorNumber - 1].online = false;
  zones[sensorNumber - 1].state = READY;

  Serial.println("SUCCESS! UART Mode Activated + Saved!");
  Serial.println("NEXT STEP: Sensor ki power 2 sec band karke on karo (power cycle).");
  Serial.println("Uske baad sensor UART pins par lagao: Green->D16, White->D17, Red->VIN, Black->GND");
}

void handleSerialInput() {
  while (Serial.available() > 0) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      cmdBuf.trim();
      cmdBuf.toUpperCase();
      if (cmdBuf == "SCAN") {
        refreshOnlineSensors(true);
      } else if (cmdBuf.startsWith("SET ")) {
        int num = cmdBuf.substring(4).toInt();
        if (num >= 1 && num <= 8) programSensorToI2C(num);
        else Serial.println("Use: SET 1 to SET 8");
      } else if (cmdBuf.startsWith("UART ")) {
        int num = cmdBuf.substring(5).toInt();
        if (num >= 1 && num <= 8) programSensorToUART(num);
        else Serial.println("Use: UART 1 to UART 8");
      }
      cmdBuf = "";
    } else {
      cmdBuf += c;
    }
  }
}

// ======================== 4. SETUP & MAIN LOOP (FAST) ========================

void setup() {
  Serial.begin(9600);
  pinMode(ONBOARD_LED, OUTPUT);
  digitalWrite(ONBOARD_LED, LOW);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(400000);
  Wire.setTimeOut(20);

  for (int i = 0; i < NUM_SENSORS; i++) {
    zones[i].online       = false;
    zones[i].state        = READY;
    zones[i].enterHits    = 0;
    zones[i].lastSeenMs   = 0;
    zones[i].breakStartMs = 0;
  }

  delay(300);
  refreshOnlineSensors(false);
}

void loop() {
  handleSerialInput();

  unsigned long now = millis();
  bool anyActive = false;

  for (int i = 0; i < NUM_SENSORS; i++) {
    if (!zones[i].online) continue;

    if (zones[i].state == BREAK_5_SEC) {
      if (now - zones[i].breakStartMs >= BREAK_TIME_MS) {
        zones[i].state     = READY;
        zones[i].enterHits = 0;
      }
      continue;
    }

    uint16_t dist = 0, strength = 0;
    if (!readTFMiniI2C(SENSOR_ADDR[i], dist, strength)) {
      Wire.beginTransmission(SENSOR_ADDR[i]);
      zones[i].online = (Wire.endTransmission() == 0);
      continue;
    }

    bool personInZone = ((dist >= 1 && dist <= MAX_DIST_CM) || strength >= 60000);

    if (zones[i].state == READY) {
      if (personInZone) {
        zones[i].enterHits++;
        if (zones[i].enterHits >= ENTER_HITS) {
          zones[i].state      = ACTIVE_IN_RANGE;
          zones[i].lastSeenMs = now;
          Serial.println(CMD_IN[i]);
        }
      } else {
        zones[i].enterHits = 0;
      }
    }
    else if (zones[i].state == ACTIVE_IN_RANGE) {
      if (personInZone) {
        zones[i].lastSeenMs = now;
      } else if (now - zones[i].lastSeenMs >= EXIT_CONFIRM_MS) {
        zones[i].state        = BREAK_5_SEC;
        zones[i].breakStartMs = now;
        Serial.println(CMD_OUT[i]);
      }
    }

    if (zones[i].state == ACTIVE_IN_RANGE) anyActive = true;
  }

  digitalWrite(ONBOARD_LED, anyActive ? HIGH : LOW);
}
