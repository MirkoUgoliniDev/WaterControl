<div align="center">

# 💧 WaterControl

**Smart water shut-off controller for the home: an ultrasonic meter on RS485, a motorised valve,
leak protection and native Home Assistant integration over MQTT. Firmware and PCB in one repository.**

![ESP32-S3](https://img.shields.io/badge/MCU-ESP32--S3-E7352C?logo=espressif&logoColor=white)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-6.1-blue)
![C++](https://img.shields.io/badge/C%2B%2B-RAII-00599C?logo=cplusplus&logoColor=white)
![KiCad](https://img.shields.io/badge/KiCad-10-314CB0?logo=kicad&logoColor=white)
![Home Assistant](https://img.shields.io/badge/Home%20Assistant-MQTT%20discovery-41BDF5?logo=homeassistant&logoColor=white)
![Status](https://img.shields.io/badge/status-prototype%20v0.1-orange)

[What it does](#what-it-does) · [Hardware](#hardware) · [Firmware](#firmware) · [Home Assistant](#home-assistant-integration) · [Getting started](#getting-started)

<img src="Docs/images/pcb-3d.png" alt="WaterControl PCB, 3D render" width="820">

| 🔧 Hardware | 💻 Firmware | 🏠 Integration |
|:-:|:-:|:-:|
| 140 × 85 mm, 2-layer PCB | ESP-IDF 6.1, C++ with RAII | Home Assistant over MQTT discovery |
| ESP32-S3 with 16 MB flash, 8 MB PSRAM | meter, valve and leak guard run offline | valve, sensors, alarms, firmware update |
| four isolated electrical domains | OTA with A/B slots and rollback | Wi-Fi setup from a local web portal |

</div>

---

## Table of contents

1. [What it does](#what-it-does)
2. [System overview](#system-overview)
3. [Repository layout](#repository-layout)
4. [Hardware](#hardware)
   - [Board at a glance](#board-at-a-glance)
   - [Main components](#main-components)
   - [Power architecture and isolation](#power-architecture-and-isolation)
   - [GPIO map: the firmware ↔ PCB contract](#gpio-map-the-firmware--pcb-contract)
   - [Valve drive circuit](#valve-drive-circuit)
   - [Position feedback](#position-feedback)
   - [Connectors](#connectors)
   - [Schematics](#schematics)
5. [Firmware](#firmware)
   - [Architecture](#architecture)
   - [Components](#components)
   - [Boot sequence](#boot-sequence)
   - [Valve state machine](#valve-state-machine)
   - [Leak protection](#leak-protection)
   - [Status LED codes](#status-led-codes)
   - [Flash layout and OTA](#flash-layout-and-ota)
6. [Home Assistant integration](#home-assistant-integration)
7. [Getting started](#getting-started)
8. [Testing](#testing)
9. [Design rules](#design-rules)
10. [Project status and roadmap](#project-status-and-roadmap)
11. [Documentation index](#documentation-index)

---

## What it does

WaterControl sits next to the main water meter and keeps watch over the domestic supply:

| | Feature | How |
|---|---|---|
| 📈 | **Reads the water meter** | Panda PWM-S ultrasonic meter, Modbus RTU over isolated RS485 (total, flow, temperature, pressure, reverse volume, operating hours) |
| 🚰 | **Opens and closes the main valve** | Caleffi 644 motorised 3-point valve, 24 V AC, driven through two relays with a hardware/software interlock |
| 🔎 | **Knows where the valve is** | auxiliary micro-switch of the valve read through two optocouplers, filtered and cross-checked |
| 🚨 | **Detects leaks** | continuous flow too long, too much volume in one draw, meter gone silent; optional automatic shut-off |
| 🏠 | **Talks to Home Assistant** | MQTT auto-discovery: valve entity, sensors, alarms, switches, buttons and a firmware `update` entity |
| 📶 | **Configures itself without a cable** | Wi-Fi STA with access-point fallback and a local web portal |
| ⬆️ | **Updates over the air** | A/B slots with automatic rollback, triggered from Home Assistant, a URL or a browser upload |
| 💡 | **Explains itself at a glance** | one RGB LED whose *rhythm* carries the meaning and whose *colour* reinforces it |

> [!IMPORTANT]
> The local protection (meter → leak guard → valve) runs **on the device** and does not need
> Wi-Fi, the broker or Home Assistant. The network only adds remote visibility and control.

---

## System overview

<p align="center">
  <img src="Docs/images/system-installation.svg" alt="Typical installation: manual stop valve, Panda water meter, Caleffi motorised valve and the WaterControl controller with its wiring" width="100%">
</p>

The meter and the motorised valve sit on the main water pipe, downstream of a manual stop valve.
The WaterControl box reads the meter over RS485 (J2, which also powers the meter with 12 V) and
reports to Home Assistant over Wi-Fi/MQTT. The electronics run from a 12 V DC supply (J1).

The **motorised valve is powered and driven at 24 V AC** (orange in the drawing), from its own
230 V → 24 V AC transformer:

| Step | Path |
|---|---|
| Supply | transformer 24 V AC → **J3** → fuse **F1** T 500 mA → MOVs RV1/RV2 |
| Drive | **K2** enables the motor, **K1** selects OPEN or CLOSE → **J4** (common / OPEN / CLOSE) → valve |
| Position | the valve's micro-switch switches the same 24 V AC back on **J5** → optocouplers U4/U5 → GPIO7/8 |

This 24 V AC circuit is galvanically separate from the 12 V input and from the 5 V / 3.3 V logic.

```mermaid
flowchart LR
    subgraph HOME["🏠 Home network"]
        HA["Home Assistant"]
        BROKER["MQTT broker"]
        HA <--> BROKER
    end

    subgraph BOARD["WaterControl board"]
        direction TB
        MCU["ESP32-S3<br/>Waveshare DEV-KIT N16R8-U"]
        RS485["Isolated RS485<br/>Waveshare TTL to RS485 (C)"]
        DRV["PC817 U6/U7 → ULN2003A<br/>+ relays K1/K2 (12 V coils)"]
        OPTO["2 × PC817<br/>optocouplers"]
        LED["WS2812B<br/>status LED"]
        MCU -- "UART2<br/>GPIO17/18" --> RS485
        MCU -- "GPIO5/6" --> DRV
        OPTO -- "GPIO7/8" --> MCU
        MCU -- "GPIO38 RMT" --> LED
    end

    METER["💧 Panda PWM-S<br/>ultrasonic meter"]
    VALVE["🚰 Caleffi 644<br/>motorised valve 24 V AC"]
    PSU12["12 V DC supply"]
    AC24["24 V AC transformer"]

    BROKER <== "Wi-Fi / MQTT" ==> MCU
    RS485 <-- "Modbus RTU<br/>A+/B-" --> METER
    DRV -- "OPEN / CLOSE" --> VALVE
    VALVE -- "aux micro-switch" --> OPTO
    PSU12 --> BOARD
    PSU12 -. "12 V via J2" .-> METER
    AC24 --> DRV
```

---

## Repository layout

```text
WaterControl/
├── Firmware/                 ESP-IDF 6.1 project (target esp32s3)
│   ├── main/                 main.cpp: wiring of components, GPIO constants, command queue, interlock
│   ├── components/           independent C++ components (see below)
│   ├── docs/                 hardware map, architecture, OTA, provisioning, reviews, datasheets
│   ├── tests/host/           host-side unit/regression tests (run.cmd, optional ASan)
│   ├── partitions.csv        16 MB flash map with two 4 MiB OTA slots
│   └── sdkconfig.defaults    base configuration (PSRAM Octal, flash 16 MB, console…)
├── PCB/                      KiCad 10 project
│   ├── WaterControl-PCB.*    root schematic, PCB, project, design rules
│   ├── MCU / Power / RS485 / Control .kicad_sch   hierarchical sheets
│   ├── libraries/            KiCadGen symbols/footprints/3D + WaterControl.pretty
│   ├── fabrication/jlcpcb/   Gerber + drill files and order notes for JLCPCB (bare PCB)
│   └── tools/                Python scripts that built the first revisions (historical, see note below)
├── Docs/
│   └── images/               3D renders, copper views and schematic exports used by this README
├── scripts/                  repository maintenance scripts
├── CLAUDE.md                 project-wide instructions for Claude Code
└── .claude/                  shared Claude Code agents and settings
```

Each sub-project keeps its own detailed documentation:
[`Firmware/README.md`](Firmware/README.md) · [`PCB/README.md`](PCB/README.md) · [`PCB/README.it.md`](PCB/README.it.md) (Italian, most detailed).

---

## Hardware

### Board at a glance

| Top (3D render) | Bottom (3D render) |
|---|---|
| ![PCB top](Docs/images/pcb-top.png) | ![PCB bottom](Docs/images/pcb-bottom.png) |

<p align="center">
  <img src="Docs/images/pcb-3d-io.png" alt="WaterControl PCB seen from the field I/O side: pluggable terminals, relays K1/K2 and the isolated RS485 module" width="820">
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

![PCB layout](Docs/images/pcb-layout.svg)

</details>

#### Copper and ground pours

| Top copper (F.Cu) | Bottom copper (B.Cu, seen from the top) |
|---|---|
| ![Top copper](Docs/images/pcb-copper-top.png) | ![Bottom copper](Docs/images/pcb-copper-bottom.png) |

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

### Main components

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

### Power architecture and isolation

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

### GPIO map: the firmware ↔ PCB contract

This table is the contract between [`Firmware/main/main.cpp`](Firmware/main/main.cpp),
[`Firmware/docs/hardware.md`](Firmware/docs/hardware.md) and the `MCU` schematic sheet.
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

### Valve drive circuit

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

### Position feedback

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

### Connectors

| Ref | Type | Pins | Signal |
|---|---|---|---|
| J1 | Phoenix MKDS 1,5 screw, 2 p | 1 +12 V · 2 0 V | **12 V DC input** |
| J2 | Phoenix MC 1,5 pluggable, 5 p | 1 A+ · 2 B- · 3 PE · 4 +12 V · 5 0 V | **Meter**: RS485 + meter power (red/black) |
| J3 | Phoenix MC 1,5 pluggable, 2 p | 1 L · 2 N | **24 V AC** valve supply |
| J4 | Phoenix MC 1,5 pluggable, 3 p | 1 common · 2 OPEN · 3 CLOSE | **Valve motor** |
| J5 | Phoenix MC 1,5 pluggable, 3 p | 1 common · 2 NO (open) · 3 NC (not open) | **Valve feedback** |

### Schematics

The schematic is hierarchical: one root sheet and four functional sheets.

```mermaid
flowchart TB
    ROOT["WaterControl-PCB.kicad_sch<br/>(root)"]
    ROOT --> PWR["Power<br/>J1, F2, D4, C6/C7, PS1, C8/C9, H1–H4"]
    ROOT --> MCU["MCU<br/>U1 dev-kit, SW1/R6/C5"]
    ROOT --> RS["RS485<br/>U2, J2"]
    ROOT --> CTL["Control<br/>R7/R8, U6/U7, U3, C10, K1/K2, F1, RV1/RV2, J3/J4,<br/>U4/U5, R1–R4, D1/D2, C1–C4, J5"]
    MCU <-- "UART_TX / UART_RX" --> RS
    MCU -- "RELAY_K1 / RELAY_K2" --> CTL
    CTL -- "FB_APERTA / FB_CHIUSA" --> MCU
```

| Sheet | Preview |
|---|---|
| Root | [![Root](Docs/images/schematic/WaterControl-PCB.svg)](Docs/images/schematic/WaterControl-PCB.svg) |
| Power | [![Power](Docs/images/schematic/WaterControl-PCB-Power.svg)](Docs/images/schematic/WaterControl-PCB-Power.svg) |
| MCU | [![MCU](Docs/images/schematic/WaterControl-PCB-MCU.svg)](Docs/images/schematic/WaterControl-PCB-MCU.svg) |
| RS485 | [![RS485](Docs/images/schematic/WaterControl-PCB-RS485.svg)](Docs/images/schematic/WaterControl-PCB-RS485.svg) |
| Control | [![Control](Docs/images/schematic/WaterControl-PCB-Control.svg)](Docs/images/schematic/WaterControl-PCB-Control.svg) |

> [!NOTE]
> The first revisions of `Control.kicad_sch`, `Power.kicad_sch` and of the PCB were **generated by the
> scripts in `PCB/tools/`**. The current revision (KiCadGen parts, 12 V relays with optocoupler drive,
> ground pours) was edited after that, so **do not re-run the old generators**: they would overwrite it.
> The KiCad files are now the source of truth.

---

## Firmware

**Platform:** ESP-IDF 6.1 · target `esp32s3` · C++ with RAII · Flash 16 MB DIO 80 MHz ·
PSRAM 8 MB Octal 80 MHz · console on UART0 115200 baud (USB Serial/JTAG as secondary).

### Architecture

Components are independent: the logic layer never touches hardware directly, it is wired together
in `main.cpp` through callbacks and a single application command queue.

```mermaid
flowchart TB
    subgraph NET["Network layer"]
        WIFI["wifi_manager<br/>STA + AP fallback"]
        PROV["provisioning<br/>HTTP portal + firmware upload"]
        MQTT["ha_mqtt<br/>client + HA discovery"]
        OTA["ota_update<br/>A/B slots, rollback"]
    end

    subgraph APP["main.cpp — application"]
        QUEUE["app_command_queue<br/>(1 valve slot + 16 aux)"]
        INTER["control_interlock"]
        CFGH["control_config"]
    end

    subgraph LOGIC["Logic layer"]
        LEAK["leak_guard<br/>flow / volume / silence"]
    end

    subgraph HW["Hardware layer"]
        METER["meter_panda<br/>Modbus RTU master"]
        VALVE["valve_3point<br/>K1/K2 + feedback"]
        SLED["status_led<br/>WS2812B via RMT"]
    end

    subgraph INFRA["Infrastructure"]
        RAII["wc_raii<br/>Mutex, Lock, GpioOut/In, UartPort…"]
        CFG["config_store<br/>NVS settings"]
    end

    METER -- "reading callback" --> LEAK
    METER -- "telemetry" --> MQTT
    LEAK -- "alarm / close request" --> QUEUE
    MQTT -- "commands" --> QUEUE
    PROV -- "settings" --> CFG
    QUEUE --> INTER --> VALVE
    VALVE -- "state" --> MQTT
    OTA <--> MQTT
    PROV -- "upload" --> OTA
    WIFI -- "got IP" --> MQTT
    APP --> SLED
    HW --> RAII
    APP --> CFG
```

### Components

| Component | Layer | Responsibility |
|---|---|---|
| [`wc_raii`](Firmware/components/wc_raii) | infrastructure | RAII wrappers: `Mutex`, `Lock`, `BinarySemaphore`, `GpioOut`, `GpioIn`, `UartPort` |
| [`config_store`](Firmware/components/config_store) | infrastructure | persistent `WaterControlSettings` in NVS |
| [`meter_panda`](Firmware/components/meter_panda) | hardware | Modbus RTU master (FC 0x03) for the Panda PWM-S, 2400 8E1 factory default or 9600 8N1 |
| [`valve_3point`](Firmware/components/valve_3point) | hardware | 3-point valve with structural interlock, travel timing, filtered dual feedback |
| [`status_led`](Firmware/components/status_led) | hardware | WS2812B diagnostic patterns with priorities |
| [`leak_guard`](Firmware/components/leak_guard) | logic | leak detection: continuous flow, volume limit, meter silence |
| [`wifi_manager`](Firmware/components/wifi_manager) | network | STA with retry budget and recovery AP |
| [`provisioning`](Firmware/components/provisioning) | network | configuration web portal (user `admin` + device password) and firmware upload |
| [`ha_mqtt`](Firmware/components/ha_mqtt) | network | MQTT client, availability/LWT, Home Assistant discovery |
| [`ota_update`](Firmware/components/ota_update) | network | OTA from manifest, URL or upload; image confirmation and rollback |

**Conventions** — every component exposes a static factory returning `std::unique_ptr` (exceptions are
disabled in ESP-IDF, so constructors never fail); resources are acquired in `create()`/`configure()`
and released in the destructor; logging only through `ESP_LOGx`.

### Boot sequence

```mermaid
sequenceDiagram
    autonumber
    participant M as main
    participant C as config_store
    participant P as meter_panda
    participant L as leak_guard
    participant V as valve_3point
    participant W as wifi_manager
    participant Q as ha_mqtt
    participant O as ota_update

    M->>C: load settings from NVS
    M->>V: create (GPIO5/6/7/8), position Unknown
    M->>P: create (UART2 GPIO17/18), start polling
    M->>L: create, attach to meter readings
    Note over M,L: local protection is active<br/>before any network service
    M->>W: start STA (or AP portal if not configured)
    W-->>M: GOT_IP (event-driven, no blocking wait)
    M->>Q: create MQTT client, publish discovery
    M->>O: check pending image
    O-->>M: confirm image when healthy (else rollback within 2 min)
```

### Valve state machine

```mermaid
stateDiagram-v2
    [*] --> Unknown : boot
    Unknown --> Opening : open command
    Unknown --> Closing : close command
    Closed --> Opening : open command
    Open --> Closing : close command / leak auto-close
    Opening --> Open : travel done
    Closing --> Closed : travel done
    Opening --> Closing : new target (latest wins)
    Closing --> Opening : new target (latest wins)
    Opening --> Fault : travel timeout
    Closing --> Fault : travel timeout
    Fault --> Unknown : reset_fault (HA button)
```

- Ordinary commands: the **latest target replaces** a pending one; forced closures keep priority.
- The application queue reserves one slot for the valve target in addition to 16 auxiliary commands,
  so a burst of OTA messages can never evict a valve command.
- A feedback inconsistency is reported (`valve_feedback_fault`) but **does not block** a forced closure.

### Leak protection

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Flowing : flow > threshold
    Flowing --> Idle : flow stops
    Flowing --> Alarm : too long / too much volume
    Idle --> Alarm : meter silent
    Flowing --> Alarm : meter silent
    Alarm --> Idle : acknowledge (HA button)
    Idle --> Disabled : protection switched off
    Disabled --> Idle : protection switched on
```

| Parameter | Default | Meaning |
|---|---|---|
| `flow_threshold_m3h` | 0.05 m³/h | below this the water is considered still |
| `continuous_minutes` | 60 min | uninterrupted flow longer than this → `ContinuousFlow` alarm |
| `volume_limit_m3` | 0.5 m³ | volume in a single draw above this → `VolumeLimit` alarm |
| `meter_silence_s` | 300 s (min.) | no valid reading for this long → `meter_silent` alarm |
| `auto_close` | off | close the valve automatically on a new alarm |
| `enabled` | on | protection active |

All parameters are editable from the portal; `auto_close` and `enabled` also from Home Assistant.
A stored alarm blocks re-opening until it is acknowledged. The silence window is computed from the
same sanitised meter configuration, so slow polling (5, 10, 60 min) is never mistaken for a fault.

### Status LED codes

**Rhythm carries the meaning, colour reinforces it** — so the code still works for colour-blind users
and at low brightness through a cabinet door.

| State | Colour | Rhythm | Meaning | What to do |
|---|:-:|---|---|---|
| `Boot` | ⚪ white | steady | starting up | wait a few seconds |
| `Provisioning` | 🔵 blue | fast blink | configuration AP active | join the device's Wi-Fi, open `http://192.168.4.1` |
| `Connecting` | 🔵 blue | double blink | Wi-Fi not associated yet | wait; if it persists check credentials |
| `Offline` | 🔵 blue | short heartbeat | Wi-Fi OK, broker unreachable | check broker; local protection still works |
| `Updating` | 🔵 blue | slow regular | OTA running / waiting for reboot | **do not remove power** |
| `Ok` | 🟢 green | short heartbeat | all good, valve idle | nothing |
| `ValveMoving` | 🟢 green | rapid blink | valve travelling | wait ~10 s |
| `MeterLost` | 🔴 red | long heartbeat | meter silent > 30 s — **leak guard is blind** | check RS485 bus and meter power |
| `Alarm` | 🔴 red | triple pulse | leak alarm to acknowledge | find the leak, acknowledge from HA |
| `Fault` | 🔴 red | almost steady | valve fault / feedback inconsistent | check wiring and diagnostics |

Full timing tables and priorities: [`Firmware/docs/status_led.md`](Firmware/docs/status_led.md).

### Flash layout and OTA

```mermaid
%%{init: {"theme": "neutral"}}%%
pie showData title 16 MB flash allocation (KiB)
    "ota_0 (slot A)" : 4096
    "ota_1 (slot B)" : 4096
    "storage (LittleFS/SPIFFS)" : 8064
    "bootloader + table + nvs + otadata + phy + gap" : 128
```

| Partition | Offset | Size | Use |
|---|---|---|---|
| bootloader | `0x000000` | 32 KB | second-stage bootloader |
| partition table | `0x008000` | 4 KB | |
| `nvs` | `0x009000` | 24 KB | configuration (`config_store`) |
| `otadata` | `0x00F000` | 8 KB | boot slot + rollback state |
| `phy_init` | `0x011000` | 4 KB | RF calibration |
| `ota_0` | `0x020000` | 4 MiB | application slot A |
| `ota_1` | `0x420000` | 4 MiB | application slot B |
| `storage` | `0x820000` | 7.875 MiB | file system (logs, web pages) |

Three ways to update, one safe path:

```mermaid
flowchart LR
    A["🏠 'Install' button<br/>HA update entity"] --> D
    B["🔗 URL published<br/>on MQTT"] --> D
    C["🌐 Browser upload<br/>local portal"] --> D
    D["write image to<br/>inactive slot"] --> E["set boot slot<br/>+ reboot"]
    E --> F{"healthy within<br/>2 minutes?"}
    F -- yes --> G["✅ image confirmed"]
    F -- no --> H["↩️ bootloader rolls back<br/>to previous version"]
```

Details: [`Firmware/docs/OTA.md`](Firmware/docs/OTA.md).

---

## Home Assistant integration

The device announces itself with MQTT discovery under `homeassistant/<component>/<device_id>/<id>/config`
and publishes state under `watercontrol/<device_id>/…` (default `device_id`: `watercontrol`).
Entity names are currently in Italian; the English meaning is given below.

```mermaid
flowchart LR
    subgraph DEV["WaterControl"]
        S["state topics<br/>watercontrol/&lt;id&gt;/…"]
        C["command topics<br/>…/set, …/ack, …/enable"]
        AV["availability<br/>(LWT)"]
    end
    subgraph HA["Home Assistant"]
        E["entities<br/>valve · sensors · switches · buttons · update"]
        AUT["automations<br/>notifications, Energy dashboard"]
    end
    S --> E
    AV --> E
    E --> C
    E --> AUT
```

**Controls**

| Entity | Type | Name in HA | State topic | Command topic |
|---|---|---|---|---|
| Valve | `valve` | Valvola | `valve/state` | `valve/set` |
| Reset valve fault | `button` | Ripristina guasto valvola | — | `valve/reset_fault` |
| Acknowledge alarm | `button` | Riconosci allarme | — | `leak/ack` |
| Leak protection | `switch` | Protezione perdite | `leak/enabled` | `leak/enable` |
| Automatic shut-off | `switch` | Chiusura automatica perdite | `leak/auto_close` | `leak/auto_close/set` |
| Firmware | `update` | Firmware | `ota/state` | `ota/set` |

**Alarms**

| Entity | Type | Name in HA | Topic |
|---|---|---|---|
| Leak alarm | `binary_sensor` | Allarme perdita | `leak/alarm` |
| Valve feedback fault | `binary_sensor` | Anomalia feedback valvola | `valve/feedback_fault` |
| Alarm reason | `sensor` | Motivo allarme | `leak/reason` |

**Measurements** (meter)

| Entity | Unit | Device class | Topic |
|---|---|---|---|
| Total consumption | m³ | `water`, `total_increasing` (Energy dashboard ready) | `meter/total` |
| Flow rate | m³/h | `volume_flow_rate` | `meter/flow` |
| Water temperature | °C | `temperature` | `meter/temperature` |
| Pressure | bar | `pressure` | `meter/pressure` |
| Reverse consumption | m³ | `water` | `meter/reverse` |
| Last month consumption | m³ | `water` | `meter/last_month` |
| Operating hours | h | `duration` | `meter/hours` |
| Current draw volume / duration | m³ / s | — / `duration` | `leak/volume`, `leak/duration` |
| Valve state (text) | — | — | `valve/state` |

**Diagnostics** — meter status, uptime, free heap, largest free block, minimum internal RAM,
dropped MQTT messages, meter read errors, OTA status.

Full review of discovery, availability and command handling:
[`Firmware/docs/MQTT_HA_REVIEW_2026-09-06.md`](Firmware/docs/MQTT_HA_REVIEW_2026-09-06.md).

---

## Getting started

### Prerequisites

| Tool | Version | Used for |
|---|---|---|
| [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) | **6.1.x** | firmware build, flash, monitor |
| [KiCad](https://www.kicad.org/) | **10** | schematic, PCB, ERC/DRC, renders |
| Python | 3.11 (KiCad bundled for `pcbnew` scripts) | PCB generators |
| MQTT broker + Home Assistant | any recent | integration |
| Custom KiCad libraries | `C:\Lavori\PCB\KiCad-CustomComponents` (`${CUSTOM_COMPONENTS}`) | U1 dev-kit and U2 RS485 symbols/footprints |

### 1. Build and flash the firmware

```powershell
cd Firmware
. $env:IDF_PATH\export.ps1
idf.py build
idf.py -p COMx flash monitor
```

- The target is already `esp32s3`; run `idf.py set-target esp32s3` only for a fresh configuration.
- The single USB-C goes through a CH334F hub to **two** ports (CH343P/UART0 and native USB): pick the right `COMx`.
- On first boot check the log reports **16 MB flash and 8 MB PSRAM**, with the antenna connected.
- After a partition-table change, run `idf.py erase-flash` once (NVS is lost, device restarts in provisioning).

### 2. First configuration

```mermaid
flowchart LR
    A["Power on"] --> B{"Wi-Fi<br/>configured?"}
    B -- no --> C["LED fast blue<br/>AP portal active"]
    C --> D["Join the device's Wi-Fi<br/>open http://192.168.4.1"]
    D --> E["Log in as admin<br/>set Wi-Fi, MQTT broker,<br/>leak thresholds"]
    E --> F["Saved to NVS<br/>reboot"]
    B -- yes --> G["Connect to Wi-Fi"]
    F --> G
    G --> H["MQTT discovery<br/>→ device appears in HA"]
    H --> I["LED green heartbeat ✅"]
```

### 3. Wiring

1. 12 V DC ≥ 2 A to **J1**.
2. Panda meter to **J2**: A+/B-/PE for RS485, red/black for its 12 V supply. Add a 120 Ω termination if the bus needs it.
3. 24 V AC valve transformer to **J3**.
4. Valve motor to **J4** (common, OPEN, CLOSE) and the auxiliary micro-switch to **J5** — check with a meter which wire is the common.
5. External antenna on the U.FL/IPEX connector of the WROOM-1U.

### 4. Work on the PCB

```powershell
cd PCB
& "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" sch erc WaterControl-PCB.kicad_sch
& "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" pcb drc --schematic-parity WaterControl-PCB.kicad_pcb
```

After moving tracks, refill the ground pours (key **B** in the PCB editor) before running the DRC.
Ready-to-upload fabrication files for JLCPCB (bare PCB) and the order parameters are in
[`PCB/fabrication/jlcpcb`](PCB/fabrication/jlcpcb/README.md); regenerate them after any PCB change.
The project libraries (symbols, footprints, 3D models) are in `PCB/libraries/`.

Regenerate the README images:

```powershell
$k = "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"
& $k pcb render --side top --quality high --width 1800 --height 1200 --zoom 1.4 -o Docs\images\pcb-top.png PCB\WaterControl-PCB.kicad_pcb
& $k pcb render --side bottom --quality high --width 1800 --height 1200 --zoom 1.4 -o Docs\images\pcb-bottom.png PCB\WaterControl-PCB.kicad_pcb
& $k pcb export svg --mode-single --layers "F.Cu,B.Cu,F.Silkscreen,Edge.Cuts" --page-size-mode 2 --exclude-drawing-sheet -o Docs\images\pcb-layout.svg PCB\WaterControl-PCB.kicad_pcb
& $k sch export svg -o Docs\images\schematic PCB\WaterControl-PCB.kicad_sch
```

---

## Testing

| Level | Where | What |
|---|---|---|
| Host unit / regression | [`Firmware/tests/host`](Firmware/tests/host) — `tests\host\run.cmd` (`--asan` optional) | valve logic and concurrency, feedback filter, interlock, command queue, config store, MQTT identity/teardown, OTA, provisioning handlers and input validation, Wi-Fi lifecycle, RAII lifecycle, parser fuzzing |
| Discovery contract | `tests/host/check_discovery.py`, `check_mqtt_identity.py` | MQTT discovery payloads must stay consistent — update with every discovery change |
| Hardware design | KiCad ERC + DRC with schematic parity | 0 / 0 / 0 required before ordering |
| Bench and field | [`Firmware/docs/testing.md`](Firmware/docs/testing.md), field-test procedure | relays, feedback, RS485, leak alarm, broker loss, OTA install and rollback |

---

## Design rules

- **One GPIO map, two sides.** Pins live in `main.cpp` + `docs/hardware.md` *and* in the `MCU` sheet of the schematic.
- **Isolation is sacred.** `GND`, `GNDPWR`, `PE` and the valve circuit are never joined; the design rules keep 2 mm between the domains, pours included.
- **Protection first, network second.** Meter and leak guard start before Wi-Fi; no network outage can disable them.
- **Break-before-make** on the valve relays; forced closures always win.
- **RAII everywhere** in C++: no global resource without a clear owner, deterministic cleanup.
- **Every footprint has a real 3D model**, or the exception is stated explicitly.
- **The KiCad files are the source of truth.** After every change: refill the zones, then ERC, DRC and schematic parity must all be 0.
- **Datasheets decide values.** Component values and voltages follow the PDFs in `Firmware/docs/` (relays, MOV, valve, RS485 module, DC/DC, meter).

---

## Project status and roadmap

| Area | Status |
|---|---|
| Firmware core (meter, valve, leak guard, MQTT, OTA, portal) | ✅ implemented, host-tested, reviewed |
| PCB v0.1 (140 × 85 mm) | ✅ ERC/DRC/parity clean, ground pours and teardrops done, ready for prototype review |
| Prototype bring-up | ⏳ pending: power-up, relay state at reset, PS1 thermal, Wi-Fi/relay transients |
| GPIO15 provisioning button | ⏳ wired on the PCB, firmware handling to do |
| Relays | ⚠️ VE-12H-K is a discontinued series (2020): check availability before ordering |
| PS1 footprint holes | ⏳ 0.75 mm from the generated footprint, to verify against the Traco drawing |
| Antenna hole Ø 8.5 mm | ⏳ provisional, to verify against the real connector |
| EMC / safety certification | ❌ not done — the design is not a certified product |

> [!CAUTION]
> This board switches mains-derived 24 V AC and controls the main water supply. It is a prototype:
> validate it on the bench before installing it, and keep a manual shut-off valve in the line.
> Using a 230 V AC valve requires different MOVs (S14K275), different feedback resistors and larger
> creepage distances.

---

## Documentation index

| Topic | Document |
|---|---|
| Hardware map, power, pins | [`Firmware/docs/hardware.md`](Firmware/docs/hardware.md) |
| Firmware overview | [`Firmware/docs/firmware.md`](Firmware/docs/firmware.md) |
| Architecture | [`Firmware/docs/architecture_watercontrol.md`](Firmware/docs/architecture_watercontrol.md) |
| Valve feedback | [`Firmware/docs/valve_feedback.md`](Firmware/docs/valve_feedback.md) |
| Status LED | [`Firmware/docs/status_led.md`](Firmware/docs/status_led.md) |
| Provisioning portal | [`Firmware/docs/provisioning.md`](Firmware/docs/provisioning.md) |
| OTA | [`Firmware/docs/OTA.md`](Firmware/docs/OTA.md) |
| Testing | [`Firmware/docs/testing.md`](Firmware/docs/testing.md) |
| Software components | [`Firmware/components/README.md`](Firmware/components/README.md) |
| PCB (detailed, Italian) | [`PCB/README.it.md`](PCB/README.it.md) |
| Design reviews | `Firmware/docs/REVIEW_*.md` |
| Datasheets | `Firmware/docs/{Contatore, Valvola, Rele, MOV, RS485Module, DCDC, ESP32-S3}` |

---

<div align="center">
<sub>WaterControl — ESP32-S3 · ESP-IDF 6.1 · KiCad 10 · Home Assistant</sub>
</div>
