# Stick Of Power firmware

Flight-computer firmware for the Rev A **Stick Of Power** board (ESP32-S3-WROOM-1-N16R8).

The sketch is a bring-up, logging, telemetry and apogee-deployment program. It has **not flown**. Treat the first ignition test as a bench test with a dummy load, not a live pyrotechnic.

## Build target

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| ESP32 Arduino core | **3.3.5** |
| Flash size | **16 MB** |
| PSRAM | **OPI PSRAM** (8 MB on the N16R8 module) |
| Partition scheme | **16M Flash (3MB APP/9.9MB FATFS)** |
| USB mode | Hardware CDC and JTAG |
| USB CDC on boot | Enabled |
| Upload speed | 921600 |
| CPU frequency | 240 MHz (default) |

Exact FQBN used for the verified build:

```
esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600
```

### Compile

```bash
arduino-cli compile \
  --fqbn 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600' \
  firmware/StickOfPower
```

Verified result with Arduino CLI 1.5.0 and esp32 core 3.3.5:

```
Sketch uses 451623 bytes (14%) of program storage space. Maximum is 3145728 bytes.
Global variables use 24272 bytes (7%) of dynamic memory, leaving 303408 bytes for local variables.
```

### Upload

Put the board in download mode if needed (`BOOT` held while tapping `EN`, or use the J1 header), then:

```bash
arduino-cli upload -p COM5 \
  --fqbn 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600' \
  firmware/StickOfPower
```

Replace `COM5` with the board's port. Open the USB CDC serial port at **115200 baud**.

## Libraries

Install these exact versions (Arduino Library Manager or `arduino-cli lib install`):

| Library | Version | Used for |
|---|---|---|
| Adafruit LSM6DS | 4.7.4 | LSM6DS3TR 6-axis IMU |
| Adafruit ADXL375 | 1.1.2 | ±200 g high-G accelerometer |
| Adafruit BMP3XX Library | 2.1.6 | BMP388 pressure / altitude |
| TinyGPSPlus | 1.0.3 | NMEA parsing from the ATGM336H |
| LoRa | 0.8.0 | RFM95W 868 MHz telemetry |
| Adafruit BusIO | 1.17.4 | dependency |
| Adafruit Unified Sensor | 1.1.15 | dependency |

The ESP32 core also needs the built-in `SD`, `SPI`, `Wire`, `SPI` and `FS` libraries, which ship with the core.

## Pin map (final Rev A netlist)

| Function | ESP32-S3 pin | Header pin | Notes |
|---|---|---|---|
| I²C SDA | IO8 | U10.12 | 4.7 kΩ pull-up |
| I²C SCL | IO9 | U10.17 | 4.7 kΩ pull-up |
| LSM6DS3TR INT1 | IO4 | U10.4 | optional |
| ADXL375 INT1 / battery sense | IO6 | U10.6 | **shared net — see errata** |
| ADXL375 INT1 (tied) | IO7 | U10.7 | tied to IO6 on the PCB |
| Buzzer | IO10 | U10.18 | AC-coupled through C9 |
| Igniter gate | IO11 | U10.19 | R1 220 Ω → AO3400A gate |
| GPS RX (ESP32 receive) | IO17 | U10.10 | ← ATGM336H TXD |
| GPS TX (ESP32 transmit) | IO18 | U10.11 | → ATGM336H RXD |
| LoRa CS | IO5 | U10.5 | RFM95W |
| LoRa SCK | IO13 | U10.21 | RFM95W |
| LoRa MISO | IO14 | U10.22 | RFM95W |
| LoRa MOSI | IO21 | U10.23 | RFM95W |
| LoRa DIO0 | IO47 | U10.24 | RFM95W |
| LoRa RST | IO48 | U10.25 | RFM95W |
| microSD CS | IO2 | U10.38 | |
| microSD SCK | IO38 | U10.31 | |
| microSD MISO | IO15 | U10.8 | |
| microSD MOSI | IO16 | U10.9 | |
| USB D− | IO19 | U10.13 | native USB |
| USB D+ | IO20 | U10.14 | native USB |
| Console TXD0 | IO43 | U10.36 | J1.3 |
| Console RXD0 | IO44 | U10.37 | J1.4 |
| Boot button | IO0 | U10.27 | SW1 to GND |
| Enable | EN | U10.3 | J1.6 |

The GNSS 1PPS output only drives LED2 through R3; it is **not** connected to a GPIO.

## What the firmware does

- Scans the I²C bus and initialises the LSM6DS3TR, ADXL375 and BMP388.
- Parses GNSS NMEA at 9600 baud on `Serial1`.
- Logs a CSV row to `/flight.csv` on the microSD card at 10 Hz.
- Sends a LoRa telemetry packet every 2 s at 868 MHz.
- Runs a simple flight state machine: `IDLE → ARMED → BOOST → APOGEE → FIRED → LANDED`.
- Fires the igniter once at apogee if armed and at least 100 m above the pad.
- Provides a USB serial console with ARM / DISARM / FIRE / TEST / CAL / STATUS / HELP.

### Serial commands

| Command | Action |
|---|---|
| `ARM` | Arm the flight state machine and zero the ground altitude |
| `DISARM` | Disarm and open the igniter output |
| `FIRE` | One-shot deployment pulse (1 s), only while armed |
| `TEST` | 250 ms bench pulse through the igniter output, only while armed; does **not** latch deployment |
| `CAL` | Set the current altitude as ground reference |
| `STATUS` | Print the current state, sensors and GPS |
| `HELP` | List commands |

Commands are case-insensitive and terminated by CR or LF.

## Safety and known Rev A errata

1. **No galvanic isolation.** The 12 V load is switched by a direct low-side AO3400A MOSFET driven from IO11 through R1. There is no optocoupler on the final board. The 12 V return and logic ground are common. Fuse the 12 V feed and keep the high-current loop away from the USB and antenna areas.
2. **Resistive loads only.** There is no flyback diode across the output. An inductive deployment device will produce a large drain spike. Use a resistive igniter, or add an external TVS/flyback diode rated for the load.
3. **Battery sense shares IO6 with ADXL375 INT1.** The ADXL375 INT1 pin is a push-pull output, so it can clamp the R14/R15 divider. Battery readings are only trustworthy if the ADXL375 INT1 trace is cut, the ADXL375 is not fitted, or the part is otherwise isolated. The firmware still logs the ADC value, but treat it as invalid on an unmodified board.
4. **ADXL interrupts are deliberately not enabled.** The driver is used in polled mode only. Do not enable the ADXL375 interrupt outputs while the battery divider is connected.
5. **GNSS 1PPS is LED-only.** There is no GPIO connection, so the firmware cannot timestamp against 1PPS.
6. **Schematic label typo.** The BMP388 block is labelled `BME388` in the schematic preview. The fitted part and BOM are **BMP388**.
7. **Apogee deployment is a good-faith algorithm, not a certified flight computer.** It requires `ARM`, launch detection above 3 g for 200 ms, descent faster than −0.5 m/s for 1 s, and at least 100 m AGL. Test the logic with a dummy load and a vacuum/pressure source before flight.

## File layout

```
firmware/
  README.md                 this file
  StickOfPower/
    StickOfPower.ino        the flight firmware
```
