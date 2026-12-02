# Stick Of Power — hardware sources

Rev A fabrication data for the 4-layer Stick Of Power board.

| File | What it is |
|---|---|
| [`../Final Flight_copy.eprj2`](../Final%20Flight_copy.eprj2) | EasyEDA Pro source project (schematic + PCB), saved 2026-11-25 |
| `StickOfPower_Assembly.step` | Full assembly STEP: board, components, vias, silkscreen, tracks and signal wires |
| `StickOfPower_Gerbers.zip` | Gerbers, drill files, drill drawing and flying-probe data |
| `StickOfPower_netlist.txt` | PADS netlist exported from the final PCB (authoritative pin map) |

## Board

- **25 mm × 128 mm**, long narrow outline with 2 mm rounded ends
- **4 copper layers** — top, bottom and two inner signal/plane layers
- Four mounting holes, edge-facing SMA, USB-C, XT30 and 12 V terminal
- 3.3 V logic; 12 V pack input and a low-side switched 12 V output

The PCB preview in the main README is the top view. Some parts are on the back side; open the EasyEDA source for the full assembly.

## Gerber archive contents

```
Gerber_TopLayer.GTL              Gerber_BottomLayer.GBL
Gerber_InnerLayer1.G1            Gerber_InnerLayer2.G2
Gerber_TopSilkscreenLayer.GTO    Gerber_BottomSilkscreenLayer.GBO
Gerber_TopSolderMaskLayer.GTS    Gerber_BottomSolderMaskLayer.GBS
Gerber_TopPasteMaskLayer.GTP     Gerber_BottomPasteMaskLayer.GBP
Gerber_BoardOutlineLayer.GKO     Gerber_DocumentLayer.GDL
Gerber_MechanicalLayer.GME       Gerber_DrillDrawingLayer.GDD
Drill_PTH_Through.DRL            Drill_NPTH_Through.DRL
Drill_PTH_Through_Via.DRL        FlyingProbeTesting.json
How-to-order-PCB.txt
```

Import the zip directly into JLCPCB. The drill files distinguish plated through-holes, non-plated through-holes and vias, and the archive includes the drill table and flying-probe file.

## Opening the source

Open `Final Flight_copy.eprj2` with **EasyEDA Pro V3.2.206** or newer. The project was last saved on 25 November 2026 and exported on 1–2 December 2026.

The STEP was exported with component 3D models, vias, silkscreen, tracks and signal wires enabled, so it is the full mechanical assembly rather than a bare board.

## Integrity

SHA-256:

```
9F7F5DE617AE45DF7831CBFF12D61F991BEED9594F614CBC4E33386D2B060056  Final Flight_copy.eprj2
8DC64237C12F1608ECBB9B901C4266696858A21FF0D33ED605C32D21A9161835  StickOfPower_Assembly.step
3F7C5C08C6727468F190C04415EA53C465AB4CAA41F75C128FB419A27B14BB8B  StickOfPower_Gerbers.zip
B65AB015E420732A7EF59388E212A332EBFF26FEB7877B57258764F9714E1D9C  StickOfPower_netlist.txt
```

## Fabrication notes

- The design is a **4-layer** board. Do not order it as 2-layer.
- The 12 V output is a direct low-side MOSFET switch on Rev A; there is no optocoupler or galvanic isolation. See the errata in the main README.
- The battery-sense divider shares the `ADXL_INT1` net on IO6/IO7. Read the errata before relying on battery telemetry.
- The BMP388 block is labelled `BME388` in the schematic; the BOM and fitted part are BMP388.
