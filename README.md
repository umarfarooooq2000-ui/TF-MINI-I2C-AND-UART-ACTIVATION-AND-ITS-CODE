I’ll prepare repository-specific documentation for both Arduino sketches, including wiring, setup, commands, detection behavior, troubleshooting, and safety notes.# TFmini-S & TFmini Plus I2C/UART Controller

Arduino firmware for the **ESP32** to configure, switch, and operate up to eight Benewake TFmini-S or TFmini Plus sensors.

## Features

- Support for eight independently addressed sensors
- Assign I2C addresses `0x10`–`0x17`
- Convert UART sensors to I2C
- Convert I2C sensors back to UART
- Scan all I2C sensor addresses
- Detect entry and exit independently for every zone
- Send serial trigger strings for installations or external automation
- Independent 5-second cooldown for each sensor
- 3.3 V/5 V wiring precautions and troubleshooting guidance

---

# Repository Files

| File | Purpose |
|---|---|
| `TF MINI UART TO I2C CODE.INO` | Configures a UART TFmini-S sensor and assigns a unique I2C address |
| `TFMINI I2C TO UART CONVERT.INO` | Operates TFmini Plus sensors over I2C and converts them back to UART |

---

# Hardware

## Recommended ESP32 Board

ESP32 Dev Module

## I2C Pins

| ESP32 Pin | TFmini Pin |
|---|---|
| GPIO 21 | White — SDA |
| GPIO 22 | Green — SCL |
| 3.3 V | Optional 4.7 kΩ pull-up |
| 5 V | Sensor Red wire |
| GND | Sensor Black wire |

Add 4.7 kΩ pull-up resistors:

```text
GPIO 21 / SDA → 4.7 kΩ → 3.3 V
GPIO 22 / SCL → 4.7 kΩ → 3.3 V
```

## UART Programming Pins

| ESP32 Pin | TFmini Pin |
|---|---|
| GPIO 16 / UART RX | Green — Sensor TX |
| GPIO 17 / UART TX | White — Sensor RX |
| 5 V | Sensor Red wire |
| GND | Sensor Black wire |

All sensor grounds must share the ESP32 ground.

> ⚠️ Do not connect 5 V directly to ESP32 GPIO pins. Confirm each sensor revision's voltage and pinout before connecting it.

---

# Address Table

| Sensor | I2C Address |
|---|---|
| 1 | `0x10` |
| 2 | `0x11` |
| 3 | `0x12` |
| 4 | `0x13` |
| 5 | `0x14` |
| 6 | `0x15` |
| 7 | `0x16` |
| 8 | `0x17` |

---

# Conversion Method

## 1. UART to I2C

### Preparation

Use only one sensor during programming.

1. Disconnect existing I2C sensors.
2. Connect the sensor to ESP32 UART:
   - Red → 5 V
   - Black → GND
   - Green → GPIO 16
   - White → GPIO 17
3. Upload `TF MINI UART TO I2C CODE.INO`.
4. Open Serial Monitor.
5. Set baud rate to `9600`.
6. Enable **New Line** or **Both NL & CR**.
7. Enter the command:

```text
SET 1
```

For the next sensor, disconnect the programmed sensor and repeat the procedure with:

```text
SET 2
```

Continue through:

```text
SET 8
```

### Commands Sent to the Sensor

```text
5A 05 0B <address> <checksum>
5A 05 0A 01 6A
5A 04 11 6F
```

These commands set the address, enable I2C mode, and save the configuration.

### After Programming

1. Wait for the success message.
2. Remove sensor power for at least two seconds.
3. Reapply power.
4. Wire the sensor to GPIO 21 and GPIO 22.
5. Attach its correct white and green wires to SDA and SCL.

## 2. I2C to UART

1. Upload `TFMINI I2C TO UART CONVERT.INO`.
2. Connect the I2C sensor to the ESP32:
   - Red → 5 V
   - Black → GND
   - White → GPIO 21
   - Green → GPIO 22
3. Open Serial Monitor at `9600` baud.
4. Verify the sensor using:

```text
SCAN
```

5. Convert the sensor using its address number:

```text
UART 1
```

Use `UART 2` through `UART 8` for the corresponding sensors.

### Commands Sent to the Sensor

```text
5A 05 0A 00 69
5A 04 11 6F
```

These commands enable UART mode and save the setting permanently.

### After Conversion

1. Wait for the success message.
2. Remove sensor power for at least two seconds.
3. Reapply power.
4. Move the sensor to the UART pins:
   - Green → GPIO 16
   - White → GPIO 17
   - Red → 5 V
   - Black → GND

---

# Serial Commands

| Command | Description |
|---|---|
| `SCAN` | Check all addresses and display detected distances |
| `SET 1`–`SET 8` | Assign address `0x10`–`0x17` and enable I2C |
| `UART 1`–`UART 8` | Switch the selected I2C address back to UART |

Example:

```text
SCAN
SET 3
UART 3
```

Enter commands with **New Line** enabled.

---

# Detection Behavior

A sensor is considered active when:

- Distance is between `1` and `120` cm, or
- Reported signal strength reaches `60000`

The `TFMINI I2C TO UART CONVERT.INO` sketch triggers immediately after the first valid reading.

After a zone exits, the sensor waits `350 ms` for exit confirmation. It then starts a `5-second` cooldown before detecting another entry.

## Zone Output Strings

| Sensor | Entry | Exit |
|---|---|---|
| 1 | `*A#` | `A` |
| 2 | `*B#` | `B` |
| 3 | `*C#` | `C` |
| 4 | `*D#` | `D` |
| 5 | `*E#` | `E` |
| 6 | `*F#` | `F` |
| 7 | `*G#` | `G` |
| 8 | `*H#` | `H` |

These outputs are written to Serial Monitor at `9600` baud.

---

# Installation Wiring

## Eight Sensors in I2C Mode

```text
All Red wires    → external 5 V supply positive
All Black wires  → external 5 V supply negative
                  → ESP32 GND
White wires      → ESP32 GPIO 21 / SDA
Green wires      → ESP32 GPIO 22 / SCL
```

## Power Supply

Use a stable 5 V supply with sufficient current. A 3 A supply is a suitable starting point for eight sensors.

If possible, add bulk and ceramic capacitors at the supply input to reduce voltage drops.

---

# Arduino Setup

1. Install the latest Arduino ESP32 board package.
2. Select **ESP32 Dev Module**.
3. Select the correct COM port.
4. Open the required `.INO` file.
5. Upload the sketch.
6. Open Serial Monitor.
7. Set baud to `9600`.
8. Run `SCAN`.

No external libraries are required because both sketches use the built-in `Wire.h` library.

---

# Troubleshooting

## Sensor Not Found

- Confirm that the sensor is powered.
- Check the red and black wires.
- Verify TX/RX or SDA/SCL direction.
- Use only one sensor while assigning addresses.
- Remove all I2C sensors before UART programming.
- Power-cycle after every mode or address change.

## I2C Address Already Occupied

Only connect one sensor when assigning or changing addresses. Two sensors with the same address can interfere with I2C communication.

## Sensor Detecting Incorrectly

- Adjust `MAX_DIST_CM`.
- Check the sensor mounting angle.
- Remove reflective objects.
- Verify stable 5 V power.
- Increase pull-up strength if the bus is noisy.

## UART Programming Fails

- Try both supported firmware baud rates.
- Keep wire lengths short.
- Confirm sensor TX is connected to ESP32 RX.
- Confirm sensor RX is connected to ESP32 TX.
- Do not keep the sensor connected to the I2C bus during UART programming.
- Verify that the sensor is actually in UART mode.

## I2C Scan Reports Nothing

- Run the sketch with all sensors powered.
- Check SDA and SCL wiring.
- Verify 4.7 kΩ pull-ups to 3.3 V.
- Use 100 kHz or 400 kHz according to sensor stability.
- Confirm that address assignments match `0x10`–`0x17`.

---

# Configuration Reference

| Setting | UART → I2C | I2C → UART |
|---|---|---|
| Interface command | `5A 05 0A 01 6A` | `5A 05 0A 00 69` |
| Save command | `5A 04 11 6F` | `5A 04 11 6F` |
| Address range | `0x10`–`0x17` | Must be known before revert |
| Power cycle | Required | Required |

These command sequences should be confirmed against the exact TFmini-S or TFmini Plus firmware revision. 
```
