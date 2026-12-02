---
title: "Stick Of Power — ESP32-S3 Flight Computer"
github: "https://github.com/lelonkamelelon-a11y/StickOfPower"
description: "A long, narrow ESP32-S3 flight computer for model rockets with GPS, IMU, high-G accelerometer, barometer, LoRa telemetry and a switched 12 V deployment output."
created_at: "2026-11-19"
total_time: "24h"
---

A dated log of how the Rev A board and firmware came together. These are design and bring-up notes, not flight test results. The board has been ordered but has not flown.

## November 19, 2026: Starting the stick

The goal was a flight computer that fits a narrow model-rocket airframe: one long board instead of a stack of breakout boards. I settled on the ESP32-S3-WROOM-1-N16R8 for headroom (16 MB flash, 8 MB PSRAM, native USB, Wi-Fi/BLE), with an LSM6DS3TR for the main IMU, an ADXL375 for ±200 g launch/impact events, and a BMP388 for altitude. The GNSS is an ATGM336H-5N31 on UART, and the radio is an RFM95W-868S2 on SPI. A microSD socket, USB-C, XT30 input and a 2-pin 12 V terminal round out the interfaces.

The power tree took the longest to settle. USB-C 5 V goes through D1/D2 into `5V+`, then an AP2112K makes `USB_3V3`, which is OR-ed into `VCC` by a MAX40200. The XT30 12 V input goes through D3 into a TPS563201 buck with a 10 µH inductor, also producing `VCC`. That gives one 3.3 V rail whether the board is on USB or a pack.

![Rev A schematic](docs/schematic.png)

**Total time spent: 6h**

## November 22, 2026: Layout, RF and the long outline

The first outline was closer to circular, but the RF and connector sections kept growing. The final board is a 25 mm × 128 mm stick with 2 mm rounded ends and four mounting holes. The two SMA connectors sit at the top edge, USB-C and the XT30 are on the right edge, the debug header and microSD are in the middle, and the buzzer and boot button are toward the bottom. Keeping the ESP32 antenna area clear while fitting two SMA connectors above it was the main mechanical constraint.

On the electrical side, the 12 V and 5 V paths got wider tracks, the buck loop was kept tight around U11 and L2, and the GNSS and LoRa RF sections were separated. The board is 4-layer, with the inner layers used for routing and return paths. DRC came back clean at the end of the pass.

![PCB top view](docs/pcb.png)

**Total time spent: 6h**

## November 25, 2026: The output section, simplified

The early schematic had a PC817 optocoupler between the ESP32 and the AO3400A gate. During review I removed it. The optocoupler added a part, a current path and a failure mode without giving true galvanic isolation: the 12 V return and logic ground still meet at the MOSFET source. The final output is a direct low-side switch — `IO11` → R1 220 Ω → AO3400A gate, with R2 10 kΩ to `12V−` and D4 a 10 V gate-source clamp. The load goes between the permanent `12V+` pin and the switched `12V-OUT` pin.

That decision is the reason the board is documented as **non-isolated**. It also makes the output simpler to test: a logic-level high on IO11 turns the FET on, and a reset or unpowered ESP32 leaves R2 holding the gate low.

The same cleanup fixed the boot button. SW1 now ties `BOOT_SW` to GND, so holding it during reset pulls IO0 low. The GNSS 1PPS output was also left as an LED-only signal; it is not connected to a GPIO.

![Final wiring diagram](docs/wiring-diagram.png)

**Total time spent: 4h**

## December 1, 2026: Ordering, and the real cost

The JLCPCB order went in with the PCB and Standard PCBA service. The PCB charge was **$30.70** (engineering $25.00, board $5.70, via covering $0.00). The PCBA charge was **$369.96**, which includes the $256.10 component cost plus setup, stencil, feeder loading, SMT, hand soldering, X-ray, packaging and special-component charges. Shipping is not on the charge screenshot, so the BOM carries a separate **$30.00** assumption.

That makes the full Fabricate BOM **47 rows and $484.53**: 44 component lines totalling $53.87, plus the two JLCPCB charges and shipping. Every component row has a direct LCSC link. The BOM was saved on the Fabricate project and exported to [`BOM.csv`](BOM.csv).

![Build cost breakdown](docs/cost-breakdown.png)

**Total time spent: 3h**

## December 2, 2026: Firmware, documentation and the first real errata list

The firmware now compiles for the actual N16R8 module: 16 MB flash, OPI PSRAM, the `app3M_fat9M_16MB` partition table, and USB CDC on boot. It initialises the three I²C sensors, mounts the microSD card, starts the GNSS UART and the LoRa radio, and runs a cooperative loop with a 10 Hz CSV log, 0.5 Hz telemetry and a simple apogee state machine. `FIRE` is a one-shot 1 s pulse; `TEST` is a 250 ms bench pulse that does not latch. The build uses 451,623 bytes of program space (14%) and 24,272 bytes of globals (7%).

Writing the documentation forced me to list the things that are still wrong. The biggest is the shared `ADXL_INT1` / battery-sense net on IO6/IO7: the ADXL375 INT1 output is push-pull, so it can clamp the R14/R15 divider. The firmware deliberately does not enable ADXL interrupts, but battery readings on an unmodified board should be treated as invalid. The other items are the missing drain flyback diode, the LED-only 1PPS, and the `BME388` label on the BMP388 block.

Next steps: first-article inspection, a dummy-load test of the 12 V output, and a decision on whether to cut the ADXL INT1 trace on the first board so the battery sense can be characterised.

![Firmware architecture](docs/firmware-architecture.png)

**Total time spent: 5h**
