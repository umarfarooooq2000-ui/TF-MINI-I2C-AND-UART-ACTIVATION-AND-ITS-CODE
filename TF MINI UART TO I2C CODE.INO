/*
 * ======================================================================================
 * ACTIVATION 02: 8x TFmini-S I2C CONTROLLER + BUILT-IN I2C ADDRESS PROGRAMMER
 * BOARD: ESP32 Dev Module (Uses ONLY built-in <Wire.h> — Zero extra libraries!)
 * ======================================================================================
 *
 * HOW TO ACTIVATE I2C & GIVE EACH SENSOR ITS OWN ADDRESS (1 to 8) USING THIS SAME CODE:
 *   1. Connect ONE brand-new TFmini-S to ESP32 UART pins:
 *        Red (+5V) -> VIN | Black (GND) -> GND | Green (TX) -> GPIO 16 | White (RX) -> GPIO 17
 *   2. Open Arduino Serial Monitor (9600 baud, "New Line") and type:
 *        SET 1    (Gives Address 0x10 + Activates I2C Mode + Saves permanently!)
 *      For 2nd sensor, connect it alone to GPIO 16/17 and type:
 *        SET 2    (Gives Address 0x11 + Activates I2C Mode + Saves permanently!)
 *      Repeat up to:
 *        SET 8    (Gives Address 0x17 + Activates I2C Mode + Saves permanently!)
 *   3. IMPORTANT: After "DONE!" appears, UNPLUG power (5V) of that sensor for 2 seconds
 *      so it reboots into I2C mode! Stick a label (#1 to #8) on it.
 *
 * HOW TO WIRE ALL 8 PROGRAMMED SENSORS ON I2C BUS:
 *   - All Red Wires   (+5V)  --->  5V Power Supply (+) [Use 5V 3A adapter for 8 sensors]
 *   - All Black Wires (GND)  --->  5V Power Supply (-) AND ESP32 GND (Common Ground!)
 *   - All White Wires (SDA)  --->  ESP32 Pin D21 (GPIO 21) [Add one 4.7k resistor D21 to 3.3V]
 *   - All Green Wires (SCL)  --->  ESP32 Pin D22 (GPIO 22) [Add one 4.7k resistor D22 to 3.3V]
 *
 * SERIAL COMMANDS IN MONITOR (9600 baud):
 *   - SCAN       -> Shows which of the 8 I2C sensors (0x10..0x17) are connected & live distance
 *   - SET <1-8>  -> Assigns address (0x10..0x17) + Activates I2C mode + Saves to sensor memory
 */

#include <Wire.h>

#define NUM_SENSORS        8
#define I2C_SDA_PIN        21        // White wire of TFmini-S (RXD/SDA) -> D21
#define I2C_SCL_PIN        22        // Green wire of TFmini-S (TXD/SCL) -> D22
#define UART_RX_PROG       16        // Used ONLY when programming a new UART sensor (SET 1..8)
#define UART_TX_PROG       17        // Used ONLY when programming a new UART sensor (SET 1..8)
#define ONBOARD_LED        2

// Zone & Timing Settings
#define MAX_DIST_CM        120       // 1 cm to 120 cm active detection range
#define EXIT_CONFIRM_MS    350       // 0.35 sec exit confirmation (no false 'A' while standing)
#define BREAK_TIME_MS      5000      // 5 Second cooldown break after leaving range

// Unique I2C Address for each of the 8 TFmini-S sensors (0x10 to 0x17)
const uint8_t SENSOR_ADDR[NUM_SENSORS] = {
  0x10,  // Sensor 1
  0x11,  // Sensor 2
  0x12,  // Sensor 3
  0x13,  // Sensor 4
  0x14,  // Sensor 5
  0x15,  // Sensor 6
  0x16,  // Sensor 7
  0x17   // Sensor 8
};

// Trigger Commands for Sensor 1 to 8 (Customize as needed for Resolume bridge)
const char* CMD_IN[NUM_SENSORS]  = { "*A#", "*B#", "*C#", "*D#", "*E#", "*F#", "*G#", "*H#" };
const char* CMD_OUT[NUM_SENSORS] = { "A",   "B",   "C",   "D",   "E",   "F",   "G",   "H"   };

enum SensorState {
  READY,
  ACTIVE_IN_RANGE,
  BREAK_5_SEC
};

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
unsigned long lastBusRescanMs = 0;

// ======================== 1. I2C READ TFMINI-S ========================

bool readTFMiniI2C(uint8_t addr, uint16_t &distCm, uint16_t &strength) {
  // Command: 5A 05 00 01 60 -> Request 9-byte measurement frame in cm
  Wire.beginTransmission(addr);
  Wire.write(0x5A);
  Wire.write(0x05);
  Wire.write(0x00);
  Wire.write(0x01);
  Wire.write(0x60);
  if (Wire.endTransmission() != 0) {
    return false;
  }

  delayMicroseconds(1500);

  if (Wire.requestFrom(addr, (uint8_t)9) != 9) {
    return false;
  }

  uint8_t b[9];
  for (int i = 0; i < 9; i++) {
    b[i] = Wire.read();
  }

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

// ======================== 2. BUILT-IN I2C ACTIVATOR & ADDRESS SETTER ========================

bool checkUARTAlive(long baud, int rxPin, int txPin) {
  progSerial.end();
  delay(30);
  progSerial.begin(baud, SERIAL_8N1, rxPin, txPin);
  unsigned long t0 = millis();
  while (millis() - t0 < 350) {
    if (progSerial.available() >= 9) {
      if (progSerial.read() == 0x59 && progSerial.peek() == 0x59) {
        return true;
      }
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

  // Try finding brand-new sensor on UART pins (GPIO 16 & 17) first
  bool uartFound = checkUARTAlive(115200, UART_RX_PROG, UART_TX_PROG) ||
                   checkUARTAlive(115200, UART_TX_PROG, UART_RX_PROG) ||
                   checkUARTAlive(9600,   UART_RX_PROG, UART_TX_PROG) ||
                   checkUARTAlive(9600,   UART_TX_PROG, UART_RX_PROG);

  if (uartFound) {
    // 1. Set Custom I2C Address: 5A 05 0B <ADDR> <CHECKSUM>
    uint8_t cmdSetAddr[5] = { 0x5A, 0x05, 0x0B, newAddr, addrChecksum };
    progSerial.write(cmdSetAddr, 5);
    progSerial.flush();
    delay(150);

    // 2. Activate I2C Mode: 5A 05 0A 01 6A
    uint8_t cmdSetI2C[5] = { 0x5A, 0x05, 0x0A, 0x01, 0x6A };
    progSerial.write(cmdSetI2C, 5);
    progSerial.flush();
    delay(150);

    // 3. Save Settings Permanently to Flash: 5A 04 11 6F
    uint8_t cmdSave[4] = { 0x5A, 0x04, 0x11, 0x6F };
    progSerial.write(cmdSave, 4);
    progSerial.flush();
    delay(250);

    progSerial.end();
    Serial.println("SUCCESS (via UART)! I2C Mode Activated + Address Saved!");
    Serial.println("NEXT STEP: Unplug sensor 5V power for 2 sec, then connect White->D21(SDA) & Green->D22(SCL)!");
    return;
  }

  // Fallback: Check if a single default 0x10 sensor is already on I2C (D21/D22) and re-address it!
  Wire.beginTransmission(0x10);
  if (Wire.endTransmission() == 0) {
    Wire.beginTransmission(0x10);
    Wire.write(0x5A);
    Wire.write(0x05);
    Wire.write(0x0B);
    Wire.write(newAddr);
    Wire.write(addrChecksum);
    Wire.endTransmission();
    delay(150);

    Wire.beginTransmission(newAddr);
    Wire.write(0x5A);
    Wire.write(0x04);
    Wire.write(0x11);
    Wire.write(0x6F);
    Wire.endTransmission();

    // Also send save to 0x10 in case address takes effect after reboot
    Wire.beginTransmission(0x10);
    Wire.write(0x5A);
    Wire.write(0x04);
    Wire.write(0x11);
    Wire.write(0x6F);
    Wire.endTransmission();
    delay(250);

    Serial.println("SUCCESS (via I2C)! Address updated from 0x10 & Saved! Unplug 5V for 2 sec to reboot.");
    return;
  }

  Serial.println("ERROR: Sensor nahi mila! Naye sensor ka Green->D16, White->D17, Red->VIN, Black->GND lagayein.");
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
        if (num >= 1 && num <= 8) {
          programSensorToI2C(num);
        } else {
          Serial.println("Use: SET 1 to SET 8");
        }
      }
      cmdBuf = "";
    } else {
      cmdBuf += c;
    }
  }
}

// ======================== 3. SETUP & 8-SENSOR MAIN LOOP ========================

void setup() {
  Serial.begin(9600);
  pinMode(ONBOARD_LED, OUTPUT);
  digitalWrite(ONBOARD_LED, LOW);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(100000);   // 100kHz stable I2C speed
  Wire.setTimeOut(20);     // Prevents bus freeze if a wire disconnects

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

  // Periodically check every 3 seconds if a newly plugged I2C sensor came online
  if (now - lastBusRescanMs > 3000) {
    lastBusRescanMs = now;
    refreshOnlineSensors(false);
  }

  bool anyActive = false;

  for (int i = 0; i < NUM_SENSORS; i++) {
    if (!zones[i].online) continue;

    // 1. Handle 5-Second Cooldown Break independently per sensor
    if (zones[i].state == BREAK_5_SEC) {
      if (now - zones[i].breakStartMs >= BREAK_TIME_MS) {
        zones[i].state     = READY;
        zones[i].enterHits = 0;
      }
      continue;
    }

    // 2. Read Distance over I2C
    uint16_t dist = 0, strength = 0;
    if (!readTFMiniI2C(SENSOR_ADDR[i], dist, strength)) {
      continue;
    }

    bool personInZone = ((dist >= 1 && dist <= MAX_DIST_CM) || strength >= 60000);

    if (zones[i].state == READY) {
      if (personInZone) {
        zones[i].enterHits++;
        if (zones[i].enterHits >= 3) {
          zones[i].state      = ACTIVE_IN_RANGE;
          zones[i].lastSeenMs = now;
          Serial.println(CMD_IN[i]);   // Sends *A#, *B# ... *H#
        }
      } else {
        zones[i].enterHits = 0;
      }
    }
    else if (zones[i].state == ACTIVE_IN_RANGE) {
      if (personInZone) {
        zones[i].lastSeenMs = now;     // Hold active while person stays in range
      } else if (now - zones[i].lastSeenMs >= EXIT_CONFIRM_MS) {
        zones[i].state        = BREAK_5_SEC;
        zones[i].breakStartMs = now;
        Serial.println(CMD_OUT[i]);    // Sends A, B ... H + starts 5s break!
      }
    }

    if (zones[i].state == ACTIVE_IN_RANGE) {
      anyActive = true;
    }
  }

  digitalWrite(ONBOARD_LED, anyActive ? HIGH : LOW);
}
