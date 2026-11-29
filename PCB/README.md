# WaterControl PCB

KiCad 10 hardware design for reading a water meter over isolated RS-485, based on an ESP32-S3 and a Waveshare TTL-to-RS485 module.

## Project overview

The board combines:

- Waveshare ESP32-S3-DEV-KIT-N16R8-U controller module
- Isolated Waveshare TTL-to-RS485 interface
- 12 V input and isolated TRACO TEL 8-2411WI power supply
- Two relay outputs for valve control (12 V coils, driven through PC817 optocouplers and a ULN2003A on the 12 V side)
- Optocoupler feedback for open/closed valve position
- MOV protection and pluggable Phoenix terminal blocks
- RF cable pass-through and mounting holes

The design is split into hierarchical schematics:

```text
WaterControl-PCB.kicad_sch
├── Power.kicad_sch
├── MCU.kicad_sch
├── RS485.kicad_sch
└── Control.kicad_sch
```

## Main files

- `WaterControl-PCB.kicad_pro` — KiCad project settings and text variables
- `WaterControl-PCB.kicad_pcb` — PCB layout and routing
- `WaterControl-PCB.kicad_sch` — top-level schematic
- `Power.kicad_sch`, `MCU.kicad_sch`, `RS485.kicad_sch`, `Control.kicad_sch` — hierarchical sheets
- `WaterControl-PCB.kicad_dru` — custom design rules
- `sym-lib-table`, `fp-lib-table` — project-specific symbol and footprint libraries
- `WaterControl.pretty`, `WaterControl.3dshapes` — project-local libraries and models
- `tools/` — project generation and verification scripts

## Custom component libraries

The project uses the companion repository [KiCad-CustomComponents](https://github.com/MirkoUgoliniDev/KiCad-CustomComponents).

Set the following project text variable to the local clone location:

```text
CUSTOM_COMPONENTS = C:/path/to/KiCad-CustomComponents
```

The project also defines `WAVESHARE_ESP32_S3_LIB` for the ESP32-S3 development kit model. Update these variables if the custom component repository is moved.

## Opening the project

1. Install KiCad 10 or a compatible later KiCad version.
2. Clone this repository and the custom component repository.
3. Set `CUSTOM_COMPONENTS` in the project text variables.
4. Open `WaterControl-PCB.kicad_pro`.
5. Open the 3D Viewer with `Alt+3` to inspect the assembly.

## Design notes

`GNDPWR` and `GND` are intentionally isolated power domains. Do not connect them together unless the electrical design is changed and the isolation requirements are reviewed.

The custom 3D models may include simplified or engineering-reconstructed geometry. Verify mechanical dimensions, clearances, pin mapping and manufacturer documentation before fabrication or assembly.

## Status

This repository contains the current working design and its active project libraries. Historical snapshots and temporary verification outputs are kept out of the repository.

## License

No project license has been assigned yet. Manufacturer documentation and reference materials remain subject to their respective terms.