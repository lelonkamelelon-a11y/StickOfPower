# Stick Of Power

**A long, narrow ESP32-S3 flight computer for model rockets and high-altitude payloads.** It logs a 6-axis IMU, a ±200 g accelerometer, barometric altitude and GNSS position; streams telemetry over 868 MHz LoRa; writes a CSV flight log to microSD; and switches a 12 V deployment output from a GPIO.

**Fabricate project:** <https://fabricate.hackclub.com/projects/1693>  
**Repository:** <https://github.com/lelonkamelelon-a11y/StickOfPower>  
**Hardware sources:** [hardware/](hardware/) · **Firmware:** [firmware/](firmware/) · **BOM:** [BOM.csv](BOM.csv)

![Stick Of Power wiring diagram](docs/wiring-diagram.png)

> **Rev A status (2 December 2026):** the PCB and PCBA are ordered from JLCPCB; the firmware compiles cleanly for the N16R8 module but **has not flown**. The 12 V output is **not galvanically isolated** on this revision. Read the [safety notes](#safety-and-rev-a-errata) before connecting an igniter.

---

## What it does

- **Flight logging** — LSM6DS3TR accelerometer/gyroscope, ADXL375 ±200 g high-G accelerometer and BMP388 barometer on a shared I²C bus; 10 Hz CSV rows on microSD.
- **Position and timing** — ATGM336H-5N31 GNSS receiver (GPS + BeiDou) on UART, with an active antenna on SMA `ANT1`. The 1PPS output drives the status LED only.
- **Telemetry** — RFM95W-868S2 LoRa transceiver on SPI, 868 MHz, with SMA `ANT2`.
- **Deployment output** — one low-side switched 12 V channel on a 2-pin KF350 screw terminal, intended for a resistive igniter or release mechanism.
- **Power** — USB-C 5 V for programming and bench use, or an XT30 12 V pack. A TPS563201 buck and an AP2112K/MAX40200 USB path share a 3.3 V `VCC` rail.
- **Debug** — 6-pin J1 header with VCC, GND, TXD0, RXD0, BOOT and EN, plus a physical BOOT button and USB-C native USB.

## Board

The board is a 4-layer EasyEDA Pro design in a long stick outline with rounded ends and four mounting holes. The two SMA connectors, USB-C, XT30 and the 12 V terminal are at the board edges.

<p align="center">
  <img src="docs/pcb.png" alt="Stick Of Power PCB top view" width="300">
</p>

| Function | Part | Notes |
|---|---|---|
| MCU | **ESP32-S3-WROOM-1-N16R8** (U10) | 16 MB flash, 8 MB octal PSRAM, Wi-Fi/BLE, native USB |
| 6-axis IMU | LSM6DS3TR (U1) | accelerometer + gyroscope, I²C `0x6A` |
| High-G accelerometer | ADXL375BCCZ (U2) | ±200 g, I²C `0x53` |
| Barometer | BMP388 (U3) | pressure and temperature, I²C `0x76` |
| GNSS | ATGM336H-5N31 (U7) | GPS + BeiDou, 9600 baud UART, active antenna |
| LoRa | RFM95W-868S2 (U14) | SX1276, 868 MHz, SPI |
| microSD | U15 | dedicated SPI bus, FAT32 |
| 12 V input | XT30UPB-M (CN1) | reverse protection through D3 |
| 12 V output | KF350-3.5-2P (U4) | permanent `12V+`, switched `12V-OUT` |
| Buck converter | TPS563201DDCR (U11) + 10 µH L2 | 12 V → 3.3 V `VCC` |
| USB regulator | AP2112K-3.3 (U12) | 5V+ → `USB_3V3` |
| USB OR-ing | MAX40200 (U13) | `USB_3V3` → `VCC` |
| Output MOSFET | AO3400A (U5) | low-side switch, SOT-23 |
| USB | USB-C (USB1) | native USB D+/D−, 5.1 kΩ CC pulldowns |
| Debug | J1, 1×6 2.54 mm | VCC, GND, TXD0, RXD0, BOOT, EN |

### Schematic

![Stick Of Power schematic](docs/schematic.png)

The schematic preview labels the BMP388 block `BME388`; the fitted part and BOM are **BMP388**. This is a cosmetic label typo, not a different sensor.

### RF and power details

<p align="center">
  <img src="docs/pcb-rf-detail.png" alt="RF and connector detail" width="420">
  <img src="docs/pcb-power-detail.png" alt="Power section detail" width="420">
</p>

## Pin map

| Function | ESP32-S3 | Function | ESP32-S3 |
|---|---|---|---|
| I²C SDA | IO8 | I²C SCL | IO9 |
| LSM6DS3TR INT1 | IO4 | ADXL375 INT1 / battery sense | IO6 (IO7 tied) |
| Buzzer | IO10 | Igniter gate | IO11 |
| GPS RX ← module TXD | IO17 | GPS TX → module RXD | IO18 |
| LoRa CS | IO5 | LoRa RST | IO48 |
| LoRa SCK | IO13 | LoRa MISO | IO14 |
| LoRa MOSI | IO21 | LoRa DIO0 | IO47 |
| microSD CS | IO2 | microSD SCK | IO38 |
| microSD MISO | IO15 | microSD MOSI | IO16 |
| USB D− | IO19 | USB D+ | IO20 |
| Console TXD0 | IO43 | Console RXD0 | IO44 |
| Boot button | IO0 | Enable | EN |

Full build details, library versions and serial commands are in **[firmware/README.md](firmware/README.md)**.

## Power architecture

```
USB-C ── D1/D2 ── 5V+ ── AP2112K (U12) ── USB_3V3 ── MAX40200 (U13) ─┐
                                                                       ├── VCC (3.3 V)
XT30 12 V ── D3 ── TPS563201 (U11) + L2 10 µH ────────────────────────┘
```

- `VCC` is the OR-ed 3.3 V system rail. The ESP32, sensors, GNSS, LoRa and microSD all run from it.
- The TPS563201 feedback divider is R10 33 kΩ / R11 10 kΩ, which sets `VCC` to about 3.3 V.
- The XT30 input is reverse-polarity protected by D3 (S1M). The USB VBUS pins are protected by D1/D2.
- The battery/12 V sense divider is R14 100 kΩ / R15 22 kΩ, ratio **5.545**. It is connected to the `ADXL_INT1` net on IO6/IO7 — see the errata below.

## 12 V output

```
12V+ (U4.2) ──── load ──── 12V-OUT (U4.1) ──── U5 drain
                                                 U5 source ──── 12V−
IO11 ──── R1 220 Ω ──── U5 gate
                         R2 10 kΩ pulldown to 12V−
                         D4 BZT52C10 gate-source clamp
```

- The output is a **direct low-side N-channel MOSFET switch**. There is no optocoupler and no galvanic isolation on Rev A.
- The load goes between the permanent `12V+` pin and the switched `12V-OUT` pin.
- `IO11` high turns the MOSFET on. R2 holds the gate low when the ESP32 is reset or unpowered.
- D4 clamps the gate-source voltage; it does not protect the MOSFET drain from an inductive load. **Use a resistive igniter or add an external flyback/TVS diode.**
- Fuse the 12 V feed. `12V−` is tied to logic ground through R9 (0 Ω), which is why the output is not isolated.

## Firmware

The flight firmware lives in [`firmware/StickOfPower/StickOfPower.ino`](firmware/StickOfPower/StickOfPower.ino). It is a cooperative, non-blocking loop: I²C sensors at 50 Hz, GNSS at 1 Hz, SD logging at 10 Hz, LoRa telemetry at 0.5 Hz, and a 50 Hz flight state machine.

![Firmware architecture](docs/firmware-architecture.png)

Verified build target:

```
esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=16M,
PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600
```

- ESP32 Arduino core **3.3.5**, Arduino CLI **1.5.0**
- Program size **451,623 bytes (14%)**, globals **24,272 bytes (7%)**
- Libraries: Adafruit LSM6DS 4.7.4, Adafruit ADXL375 1.1.2, Adafruit BMP3XX 2.1.6, TinyGPSPlus 1.0.3, LoRa 0.8.0

The serial console accepts `ARM`, `DISARM`, `FIRE`, `TEST`, `CAL`, `STATUS` and `HELP` at 115200 baud. `FIRE` is a one-shot 1 s pulse and permanently latches deployment; `TEST` is a 250 ms bench pulse that does not latch.

## BOM and cost

The Fabricate BOM has **47 rows**: 44 component lines plus three JLCPCB/shipping charges.

| Item | Cost |
|---|---:|
| LCSC components (44 lines) | $53.87 |
| JLCPCB PCB fabrication | $30.70 |
| JLCPCB Standard PCBA | $369.96 |
| Shipping (assumed) | $30.00 |
| **Total** | **$484.53** |

![Build cost breakdown](docs/cost-breakdown.png)

The PCBA line includes the JLCPCB setup, stencil, component, feeder-loading, assembly, X-ray and packaging charges. Shipping is an assumption because it was not shown on the JLCPCB charge screenshot. See [`BOM.csv`](BOM.csv) for every line, LCSC part number and link.

## Repository layout

```
.
├── BOM.csv                         Fabricate BOM, 47 rows, $484.53 total
├── README.md                       this file
├── JOURNAL.md                      build log with dated entries
├── Final Flight_copy.eprj2         EasyEDA Pro source project (Rev A)
├── docs/                           schematic, PCB, wiring, firmware and cost images
├── firmware/
│   ├── README.md                   build, flash, pin map and errata
│   └── StickOfPower/
│       └── StickOfPower.ino        flight firmware
└── hardware/
    ├── StickOfPower_Assembly.step  full assembly STEP
    ├── StickOfPower_Gerbers.zip    Gerbers, drill files, flying-probe data
    └── StickOfPower_netlist.txt    PADS netlist from the final PCB
```

## Safety and Rev A errata

1. **No galvanic isolation.** The 12 V output shares ground with the ESP32 and is switched by a direct GPIO-driven MOSFET. Keep the 12 V loop short, fuse the input, and do not touch the board while a pack is connected.
2. **Battery sense is compromised by the ADXL375.** IO6 is shared by the R14/R15 divider and the ADXL375 INT1 output. INT1 is push-pull, so it can clamp the divider. The ADC reading is only valid if the INT1 trace is cut, the ADXL375 is not fitted, or the pin is otherwise isolated. The firmware deliberately does not enable ADXL interrupts.
3. **No drain flyback diode.** Resistive igniters only unless you add an external TVS/flyback diode across the load.
4. **GNSS 1PPS is LED-only.** It is not routed to a GPIO, so the firmware cannot use it for timing.
5. **The BMP388 block is labelled `BME388` in the schematic.** The fitted part is BMP388.
6. **Apogee deployment is experimental.** It requires ARM, >3 g launch detection for 200 ms, >1 s of descent, and >100 m AGL. Test with a dummy load first. This is not a certified flight computer.

## Design review

The original Arduino Forum review thread is here:  
<https://forum.arduino.cc/t/review-request-stick-of-power-esp32-s3-flight-computer-with-gps-imu-high-g-accel-barometer-lora-and-isolated-12-v-output/1468733>

It predates the removal of the optocoupler, so the “isolated output” wording in that thread no longer describes the final board.
