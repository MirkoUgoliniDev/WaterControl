# WaterControl — hardware

[← README](../README.md) · [Hardware](hardware.md) · [Schematics](schematics.md) · [Firmware](firmware.md) · [Home Assistant](home-assistant.md) · [Development](development.md)

Board, components, power and isolation, GPIO map, valve circuits, connectors and schematics.
The most detailed (Italian) notes are in [`PCB/README.it.md`](../PCB/README.it.md).

## Board at a glance

| Top (3D render) | Bottom (3D render) |
|---|---|
| ![PCB top](images/pcb-top.png) | ![PCB bottom](images/pcb-bottom.png) |

<p align="center">
  <img src="images/pcb-3d-io.png" alt="WaterControl PCB seen from the field I/O side: pluggable terminals, relays K1/K2 and the isolated RS485 module" width="820">
  <br><sub>Field I/O side: pluggable terminals J2–J5, relays K1/K2, RS485 module U2.</sub>
</p>

Where things are on the board:

| Area | What is there |
|---|---|
| Top left | ESP32-S3 dev-kit **U1** (USB-C on the left edge), provisioning button **SW1** |
| Bottom left | 12 V input **J1**, fuse **F2**, TVS **D4**, bulk capacitors, isolated DC/DC **PS1** |
| Top right | isolated RS485 module **U2** and the meter connector **J2** |
| Centre | relay drive: **R7/R8** → optocouplers **U6/U7** → **U3** ULN2003A, and the feedback optocouplers **U4/U5** |
| Right edge | relays **K1/K2**, MOVs **RV1/RV2**, fuse **F1**, valve connectors **J3/J4/J5** |

<details>
<summary><b>Copper and silkscreen layout (SVG)</b></summary>

![PCB layout](images/pcb-layout.svg)

</details>

### Copper and ground pours

| Top copper (F.Cu) | Bottom copper (B.Cu, seen from the top) |
|---|---|
| ![Top copper](images/pcb-copper-top.png) | ![Bottom copper](images/pcb-copper-bottom.png) |

The two filled areas are **two different grounds**, never joined:

- **`GND`** (logic, PS1 output) fills the area around the ESP32, the RS485 logic side and the LED side of the optocouplers;
- **`GNDPWR`** (12 V input, PS1 input) fills the bottom-left corner around J1, F2 and PS1's input.

The pours keep **2 mm** from each other, from the valve side and from the plated mounting holes, so a
metal enclosure and its screws cannot bridge the two grounds. There is no copper under the optocouplers
between their pin rows, none under PS1's isolation barrier, and none on the valve side or on the isolated
RS485 side. Following the Traco datasheet, the top layer has no copper at all under PS1 (pads only). On the top layer the `GND` pour also stays clear of the 12 V bus that crosses the logic area
on the bottom layer. Through-hole pads and vias have teardrops.

| Property | Value |
|---|---|
| Size | **140 × 85 mm**, 2 layers, corners rounded R 3 mm, 4 × M3 plated mounting holes |
| Layout | power input on the **left**, all field I/O on the **right**, ESP32 USB-C reachable from the left edge |
| Track widths | signals 0.40 mm · 3V3 0.50 mm · power 1.00 mm · vias 0.8/0.4 mm · teardrops on through-hole pads and vias |
| Ground strategy | two separate copper pours on both layers: `GND` (logic side) and `GNDPWR` (12 V input side), 2 mm apart; no pour on the valve side, under the optocouplers, under PS1's barrier or within 2 mm of the mounting holes. `PE` and the valve side stay separate |
| Extra holes | Ø 8.5 mm for the external Wi-Fi antenna (provisional), Ø 4 mm pass-through for the antenna cable right next to the ESP32's antenna connector |
| Verification | ERC 0 · DRC 0 · unconnected 0 · schematic/PCB parity 0 · **no DRC exclusions** |
| 3D models | 40/40 physical parts (U1, U2, PS1, K1, K2 from the project library `KiCadGen`) |

## Main components

| Ref | Part | Role |
|---|---|---|
| U1 | **Waveshare ESP32-S3-DEV-KIT-N16R8-U** (SKU 34549) — WROOM-1U-N16R8, 16 MB Flash QSPI, 8 MB PSRAM Octal, external antenna | controller, plugs in as a complete dev-kit on 2.54 mm headers (1.0 mm holes); KiCad part `KiCadGen:ESP32-S3-DEVKIT-NXRX` (pads 23–44 = P1, 1–22 = P2 reversed) |
| U2 | **Waveshare TTL TO RS485 (C)** | galvanically isolated RS485 transceiver, automatic direction control; KiCad part `KiCadGen:RS485` (1 PE, 2 B-, 3 A+, 4 V, 5 T, 6 R, 7 G) |
| PS1 | **Traco TEL 8-2411WI** | isolated DC/DC 9–36 V → 5 V / 1.6 A, 1500 VDC; KiCad part `KiCadGen:TEL_87-2411WI` |
| U3 | ULN2003A | relay coil driver on the **12 V side** (`+12V` / `GNDPWR`), internal flyback diodes (COM → +12 V) |
| U6, U7 | PC817 + R7/R8 680 Ω | isolate GPIO5/6 from the 12 V coil driver (LED ≈ 3 mA, transistor feeds +12 V into ULN2003A IN1/IN2) |
| C10 | 100 nF / 50 V | ULN2003A decoupling on the 12 V side |
| K1 | Fujitsu/Takamisawa **VE-12H-K** (SPDT, 12 V DC coil 400 Ω ≈ 30 mA) | valve direction: NC = CLOSE, NO = OPEN; KiCad part `KiCadGen:VE12H-K` |
| K2 | Fujitsu/Takamisawa **VE-12H-K** (SPDT, only NO used) | motor enable. Contacts 5 A NO / 3 A NC at 250 V AC; the VE series is discontinued (2020) |
| U4, U5 | PC817 | optocouplers for the valve auxiliary micro-switch |
| RV1, RV2 | TDK SIOV S14K30 | MOVs on the 24 V AC valve supply and load |
| F1 / F2 | 5×20 fuse holders | T 500 mA valve circuit / T 1.25 A 12 V input |
| D4 | TVS | 12 V input protection |
| SW1 | push-button on GPIO15 | provisioning (wired, firmware support pending) |
| J1–J5 | Phoenix Contact | 12 V screw terminal + pluggable MC 1,5 3.5 mm terminals |

## Power architecture and isolation

```mermaid
flowchart LR
    IN["J1<br/>12 V DC ≥ 2 A"] --> F2["F2<br/>T 1.25 A"] --> PROT["D4 TVS<br/>C6 220 µF · C7 100 nF"]
    PROT --> PS1["PS1 Traco TEL 8-2411WI<br/>isolated 12 V → 5 V 1.6 A"]
    PROT --> J2P["J2 pins 4/5<br/>12 V to the meter"]

    PS1 --> V5["+5 V logic"]
    V5 --> U1["ESP32-S3 dev-kit"]
    V5 --> U2["RS485 module"]
    PROT --> COILS["U3 ULN2003A<br/>+ 12 V relay coils"]
    U1 -- "GPIO5/6" --> ISO["PC817 U6/U7<br/>(LED side)"]
    ISO -. "isolated" .-> COILS
    U1 --> V33["+3V3<br/>(on-board regulator)"]
    V33 --> PULL["pull-ups<br/>feedback + button"]

    AC["J3<br/>24 V AC"] --> F1["F1<br/>T 500 mA"] --> MOV["RV1 / RV2<br/>S14K30"] --> RELAYS["K2 → K1<br/>→ J4 valve"]

    classDef pwr fill:#fde2e2,stroke:#c0392b,color:#000
    classDef logic fill:#e2f0fd,stroke:#2471a3,color:#000
    classDef ac fill:#fdf2e2,stroke:#ca6f1e,color:#000
    class IN,F2,PROT,J2P,COILS pwr
    class PS1,V5,U1,U2,ISO,V33,PULL logic
    class AC,F1,MOV,RELAYS ac
```

There are **four separate electrical domains**. They must never be tied together:

| Domain | Nets | Lives on |
|---|---|---|
| 🔴 12 V input | `+12V` / `GNDPWR` | J1, F2, D4, PS1 input, meter supply, U3 + relay coils, transistor side of U6/U7 |
| 🔵 Logic | `+5V` / `+3V3` / `GND` | PS1 output, ESP32, RS485 logic side, LED side of U6/U7 |
| 🟣 RS485 field side | `A+` / `B-` / `PE` | isolated side of U2, J2 |
| 🟠 Valve | `L_FUS` / `MOTORE` / `N` | J3, J4, J5, relay contacts, opto LEDs |

> [!WARNING]
> `GND` and `GNDPWR` are the two sides of PS1's isolation barrier, and `PE` is the reference of the
> isolated RS485 side. Joining them would defeat the isolation. The board keeps a copper-free gap
> under PS1 for this reason.

Estimated load on the 5 V rail is about 0.6–0.65 A, well under PS1's rating. The relay coils (2 × 30 mA) are fed
from the 12 V input, and the design rules keep 2 mm between the logic, 12 V and valve domains.

## GPIO map: the firmware ↔ PCB contract

This table is the contract between [`Firmware/main/main.cpp`](../Firmware/main/main.cpp),
[`Firmware/docs/hardware.md`](../Firmware/docs/hardware.md) and the `MCU` schematic sheet.
**Any change must be applied on both sides in the same commit.**

| GPIO | Header | U1 pad | Direction | Function | Firmware |
|:-:|:-:|:-:|:-:|---|:-:|
| 5 | P1.5 | 27 | out | K1 valve direction (high = OPEN) via PC817 U6 → ULN2003A IN1 | ✅ |
| 6 | P1.6 | 28 | out | K2 motor enable (high = powered) via PC817 U7 → ULN2003A IN2 | ✅ |
| 7 | P1.7 | 29 | in | `FB_APERTA` — valve open side, PC817 U4, active low | ✅ |
| 8 | P1.12 | 34 | in | `FB_CHIUSA` — valve *not open* side, PC817 U5, active low | ✅ |
| 15 | P1.8 | 30 | in | SW1 provisioning button, 10 kΩ pull-up + 100 nF, pressed = low | ⏳ wired, not handled |
| 17 | P1.10 | 32 | out | UART2 TX → RS485 module RXD | ✅ |
| 18 | P1.11 | 33 | in | UART2 RX ← RS485 module TXD | ✅ |
| 38 | P2.10 | 13 | out | on-board WS2812B RGB LED (RMT) | ✅ |
| 4 | P1.4 | 26 | — | free | — |

**Reserved — do not use:** GPIO19/20 (native USB via CH334F) · GPIO35/36/37 (Octal PSRAM) ·
GPIO43/44 (UART0 console via CH343P) · GPIO0/3/45/46 (strapping) · GPIO22–25 do not exist on the S3.

## Valve drive circuit

The Caleffi 644 is a 3-point valve: one common wire plus an OPEN and a CLOSE wire, with internal
end-stops. Two relays make it impossible to energise both directions at once:

```mermaid
flowchart LR
    L["24 V AC L<br/>(after F1)"] --> K2{"K2<br/>SPST-NO<br/>enable"}
    K2 -- "MOTORE" --> K1{"K1<br/>SPDT<br/>direction"}
    K1 -- "NO" --> OPEN["J4.2 → valve OPEN wire"]
    K1 -- "NC" --> CLOSE["J4.3 → valve CLOSE wire"]
    N["24 V AC N"] --> COM["J4.1 → valve common"]
    GPIO5["GPIO5"] -. "PC817 U6 → ULN2003A IN1" .-> K1
    GPIO6["GPIO6"] -. "PC817 U7 → ULN2003A IN2" .-> K2
```

The 12 V relay coils are driven from the 12 V input side, so the isolation of PS1 is kept:
GPIO → R7/R8 680 Ω → PC817 LED (logic side, ≈ 3 mA); the PC817 transistor feeds +12 V into the
ULN2003A input, and the ULN2003A sinks the coil current (`COM` to +12 V for the flyback diodes).
A high GPIO still energises the relay, so the firmware is unchanged.

The firmware always uses a **break-before-make** sequence, so K1 never switches under load:

```mermaid
sequenceDiagram
    participant FW as valve_3point
    participant K2 as K2 (enable)
    participant K1 as K1 (direction)
    participant V as Valve motor
    FW->>K2: de-energise
    Note over K2,V: motor unpowered
    FW->>FW: dead time
    FW->>K1: select OPEN or CLOSE
    FW->>FW: dead time
    FW->>K2: energise
    K2->>V: 24 V AC applied
    Note over V: travel ≈ 10 s (Caleffi 644248)
    V-->>FW: auxiliary micro-switch changes state
    FW->>K2: de-energise at end of travel
```

## Position feedback

The valve's auxiliary change-over micro-switch (wires 4/5/6, switching at ~80 % opening) is powered
from the valve's own 24 V AC and read through two PC817 optocouplers:

- valve side: 4.7 kΩ 0.5 W series resistor, 1N4148 anti-parallel to the opto LED (~4.8 mA);
- MCU side: 22 kΩ pull-up to 3V3 and 4.7 µF, τ ≈ 100 ms, which smooths the 50 Hz half-waves;
- signals are **active low**, with ~300 ms release delay; 5 kV isolation between the two sides.

The firmware samples both inputs every 20 ms and accepts a pair only after **400 ms of stability**:

| GPIO7 (open side) | GPIO8 (not-open side) | Feedback state | Meaning |
|:-:|:-:|---|---|
| active | inactive | `OpenSide` | valve is at least ~80 % open |
| inactive | active | `NotOpenSide` | valve is *not open* — **not** a proof of full closure |
| active | active | `BothActive` | wiring fault → feedback fault reported |
| inactive | inactive | `NeitherActive` | no 24 V AC or wiring fault → feedback fault reported |

## Connectors

| Ref | Type | Pins | Signal |
|---|---|---|---|
| J1 | Phoenix MKDS 1,5 screw, 2 p | 1 +12 V · 2 0 V | **12 V DC input** |
| J2 | Phoenix MC 1,5 pluggable, 5 p | 1 A+ (yellow) · 2 B- (green) · 3 PE · 4 +12 V (red) · 5 0 V (black) | **Meter**: RS485 + meter power |
| J3 | Phoenix MC 1,5 pluggable, 2 p | 1 L · 2 N | **24 V AC** valve supply |
| J4 | Phoenix MC 1,5 pluggable, 3 p | 1 common · 2 OPEN · 3 CLOSE | **Valve motor** |
| J5 | Phoenix MC 1,5 pluggable, 3 p | 1 common · 2 NO (open) · 3 NC (not open) | **Valve feedback** |

> [!TIP]
> **J2 jumper.** The Panda meter has a single ground (black wire) shared by its supply and its RS485
> interface. Bridge **J2.3 (PE) to J2.5** inside the J2 plug with a short *insulated* wire and ferrules
> (it crosses J2.4 at +12 V; use a twin ferrule on J2.5). This gives the isolated RS485 side the same
> reference as the meter; the ESP32 stays isolated (PS1 and the RS485 module). Without it the link
> usually works on short cables but the common mode is uncontrolled.

## Schematics

The full schematic, one sheet per section, is in **[Schematics](schematics.md)**.
