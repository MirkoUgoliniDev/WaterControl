<div align="center">

# 💧 WaterControl

**Smart water shut-off for the home: reads the water meter, closes the main valve on a leak
and reports to Home Assistant. Firmware and PCB in one repository.**

![ESP32-S3](https://img.shields.io/badge/MCU-ESP32--S3-E7352C?logo=espressif&logoColor=white)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-6.1-blue)
![KiCad](https://img.shields.io/badge/KiCad-10-314CB0?logo=kicad&logoColor=white)
![Home Assistant](https://img.shields.io/badge/Home%20Assistant-MQTT-41BDF5?logo=homeassistant&logoColor=white)
![Status](https://img.shields.io/badge/status-prototype%20v0.1-orange)
![License](https://img.shields.io/badge/license-Apache--2.0%20%C2%B7%20CERN--OHL--P%20%C2%B7%20CC%20BY-green)

<img src="Docs/images/pcb-3d.png" alt="WaterControl PCB, 3D render" width="760">

</div>

## What it does

- **Reads the water meter**: Panda PWM-S ultrasonic meter over isolated RS485 (Modbus RTU).
- **Opens and closes the main valve**: Caleffi 644 motorised valve at 24 V AC, with position feedback.
- **Detects leaks**: water running too long, too much in one draw, or the meter going silent. It can close the valve on its own.
- **Works with Home Assistant**: MQTT discovery for the valve, sensors, alarms and firmware updates.
- **Updates over the air**: two firmware slots with automatic rollback.

Leak protection runs **on the device**: it keeps working without Wi-Fi or Home Assistant.

## How it fits together

<p align="center">
  <img src="Docs/images/system-installation.svg" alt="Typical installation: 12 V supply, WaterControl controller, Home Assistant, 24 V AC transformer, and on the water pipe a manual stop valve, the Panda meter and the Caleffi motorised valve" width="100%">
</p>

The controller is powered from 12 V DC. It reads the meter over RS485, drives the valve at 24 V AC and
talks to Home Assistant over Wi-Fi. The 12 V side, the logic, the RS485 bus and the 24 V AC valve
circuit are galvanically isolated from each other.

## Quick start

```powershell
cd Firmware
idf.py build
idf.py -p COMx flash monitor
```

1. **Wire it**: 12 V on J1, meter on J2, 24 V AC on J3, valve on J4/J5 ([wiring](Docs/development.md#wiring)).
2. **Configure it**: on first boot the LED blinks blue. Join the device's Wi-Fi, open `http://192.168.4.1` and set Wi-Fi and MQTT.
3. **Use it**: the device shows up in Home Assistant by itself.

## Documentation

| | Topic | What you find |
|---|---|---|
| 🔧 | [Hardware](Docs/hardware.md) | board, components, isolation, GPIO map, connectors |
| 📐 | [Schematics](Docs/schematics.md) | the five KiCad sheets, one per section |
| 💻 | [Firmware](Docs/firmware.md) | architecture, valve and leak logic, status LED, OTA, tests |
| 🏠 | [Home Assistant](Docs/home-assistant.md) | entities, MQTT topics, first configuration |
| 🛠️ | [Development](Docs/development.md) | tools, build, PCB workflow, design rules, roadmap |
| 🔗 | [Datasheets](Docs/docLinks/README.md) | links to the manufacturers' documents (not stored in the repo) |

Sub-projects: [`Firmware/`](Firmware/README.md) (ESP-IDF 6.1) · [`PCB/`](PCB/README.md) (KiCad 10, detailed notes in [Italian](PCB/README.it.md)).

## Status

Firmware implemented and host-tested. PCB v0.1 (140 × 85 mm) passes ERC and DRC and is ready for prototype review.
Bench bring-up is next. [Full roadmap](Docs/development.md#project-status-and-roadmap).

> [!CAUTION]
> Prototype that controls the main water supply. Validate it on the bench before installing it, and
> always keep a manual stop valve in the line.

## License

| Part | License |
|---|---|
| Firmware and scripts | [Apache-2.0](LICENSE) |
| Hardware (`PCB/`) | [CERN-OHL-P v2](PCB/LICENSE) |
| Documentation and images | [CC BY 4.0](Docs/LICENSE) |

Copyright 2026 Mirko Ugolini. Details in [`NOTICE`](NOTICE).
