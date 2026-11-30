# WaterControl — development

[← README](../README.md) · [Hardware](hardware.md) · [Schematics](schematics.md) · [Firmware](firmware.md) · [Home Assistant](home-assistant.md) · [Development](development.md)

Tools, build and flash, wiring, PCB work, image regeneration, design rules and roadmap.

## Prerequisites

| Tool | Version | Used for |
|---|---|---|
| [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) | **6.1.x** | firmware build, flash, monitor |
| [KiCad](https://www.kicad.org/) | **10** | schematic, PCB, ERC/DRC, renders |
| Python | 3.11 (KiCad bundled for `pcbnew` scripts) | PCB generators |
| MQTT broker + Home Assistant | any recent | integration |
| Custom KiCad libraries | `C:\Lavori\PCB\KiCad-CustomComponents` (`${CUSTOM_COMPONENTS}`) | U1 dev-kit and U2 RS485 symbols/footprints |

## Build and flash the firmware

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

## Wiring

1. 12 V DC ≥ 2 A to **J1**.
2. Panda meter to **J2**: yellow A → J2.1, green B → J2.2, red +12 V → J2.4, black 0 V → J2.5, plus an insulated jumper J2.3–J2.5 ([details](hardware.md#connectors)). Add a 120 Ω termination if the bus needs it.
3. 24 V AC valve transformer to **J3**.
4. Valve motor to **J4** (common, OPEN, CLOSE) and the auxiliary micro-switch to **J5** — check with a meter which wire is the common.
5. External antenna on the U.FL/IPEX connector of the WROOM-1U.

## Work on the PCB

```powershell
cd PCB
& "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" sch erc WaterControl-PCB.kicad_sch
& "C:\Program Files\KiCad\10.0\bin\kicad-cli.exe" pcb drc --schematic-parity WaterControl-PCB.kicad_pcb
```

After moving tracks, refill the ground pours (key **B** in the PCB editor) before running the DRC.
Ready-to-upload fabrication files for JLCPCB (bare PCB) and the order parameters are in
[`PCB/fabrication/jlcpcb`](../PCB/fabrication/jlcpcb/README.md); regenerate them after any PCB change.
The project libraries (symbols, footprints, 3D models) are in `PCB/libraries/`.

Regenerate the documentation images (3D renders, copper views, layout, schematic SVGs) after any
PCB or schematic change:

```powershell
python scripts/render_images.py            # everything
python scripts/render_images.py 3d         # only the 3D renders (groups: 3d, copper, layout, schematic)
```

## Design rules

- **One GPIO map, two sides.** Pins live in `main.cpp` + `docs/hardware.md` *and* in the `MCU` sheet of the schematic.
- **Isolation is sacred.** `GND`, `GNDPWR`, `PE` and the valve circuit are never joined; the design rules keep 2 mm between the domains, pours included.
- **Protection first, network second.** Meter and leak guard start before Wi-Fi; no network outage can disable them.
- **Break-before-make** on the valve relays; forced closures always win.
- **RAII everywhere** in C++: no global resource without a clear owner, deterministic cleanup.
- **Every footprint has a real 3D model**, or the exception is stated explicitly.
- **The KiCad files are the source of truth.** After every change: refill the zones, then ERC, DRC and schematic parity must all be 0.
- **Datasheets decide values.** Component values and voltages follow the manufacturers' datasheets ([links](docLinks/README.md); local copies in `Firmware/docs/`, not versioned).

## Project status and roadmap

| Area | Status |
|---|---|
| Firmware core (meter, valve, leak guard, MQTT, OTA, portal) | ✅ implemented, host-tested, reviewed |
| PCB v0.1 (140 × 85 mm) | ✅ ERC/DRC/parity clean, ground pours and teardrops done, ready for prototype review |
| Prototype bring-up | ⏳ pending: power-up, relay state at reset, PS1 thermal, Wi-Fi/relay transients |
| GPIO15 provisioning button | ⏳ wired on the PCB, firmware handling to do |
| Valve anti-seize exercise | ✅ implemented and host-tested; to validate on the real valve (partial-close time, micro-switch timing) |
| Relays | ⚠️ VE-12H-K is a discontinued series (2020): check availability before ordering |
| PS1 footprint holes | ⏳ 0.75 mm from the generated footprint, to verify against the Traco drawing |
| Antenna hole Ø 8.5 mm | ⏳ provisional, to verify against the real connector |
| EMC / safety certification | ❌ not done — the design is not a certified product |

> [!CAUTION]
> This board switches mains-derived 24 V AC and controls the main water supply. It is a prototype:
> validate it on the bench before installing it, and keep a manual shut-off valve in the line.
> Using a 230 V AC valve requires different MOVs (S14K275), different feedback resistors and larger
> creepage distances.
