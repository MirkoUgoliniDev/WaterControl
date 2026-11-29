# Handoff Architect – WaterControl ESP32-S3

**Hardware di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549,
con modulo WROOM-1U-N16R8 (16 MB Flash Quad SPI, 8 MB PSRAM Octal, antenna esterna).
La [mappa hardware](hardware.md) è il riferimento per GPIO e contatti fisici.
Il LED integrato usa GPIO38; GPIO7/GPIO8 sono entrambi gestiti; solo GPIO15 resta una predisposizione non ancora gestita.

## 1. Scope

Il sistema WaterControl è un dispositivo IoT per il controllo di un impianto idrico con le seguenti funzionalità:

- acquisizione consumo da contatore via RS485
- comando della valvola tramite relè
- accesso remota e monitoraggio tramite MQTT
- provisioning iniziale Wi‑Fi con captive portal
- integrazione con Home Assistant tramite MQTT discovery

## 2. System model

```text
Environment / User
        |
        v
Home Assistant
        |
        v
MQTT Broker
        |
        v
ESP32-S3 WaterControl
  |-- UART RS485 -- Contatore acqua
  |-- GPIO --> Relè --> Valvola idraulica
  |-- Wi-Fi AP/STA -- Captive portal / provisioning
  |-- NVS -- Configuration persistence
  `-- MQTT Discovery -- Entity publishing and command handling
```

## 3. Design principles

- modularity by component
- strong boundary between hardware access and logic control
- deterministic lifecycle via RAII patterns
- no hardcoded runtime configuration in production code
- MQTT discovery aligned with Home Assistant entity model
- graceful fail-safe behavior when meter or network is unavailable

## 4. Responsibility split

### Core system
- configuration management
- startup lifecycle
- status aggregates
- system health checks

### Meter RS485 module
- UART configuration
- UART2 on GPIO17/18; Waveshare TTL TO RS485 (C) handles direction automatically
- parse response and flag invalid data
- expose data to controller layer

### Valve module
- relay output control
- open/close semantics
- state tracking and warning conditions

### MQTT module
- broker connection
- retain and availability topics
- entity discovery
- command subscription for valve commands

### Captive portal
- setup AP for initial Wi‑Fi provisioning
- local configuration UI
- transition to client mode once configured

## 5. Key decisions

### Why ESP32-S3
- ample GPIO and UART resources
- Wi‑Fi + BLE support
- suitable for embedded control and IoT automation

### Why RS485
- robust industrial interface for metering device communication
- long cable support and noise tolerance
- fits the requirements of a water meter on a plant installation

### Why relay for valve
- valve is an actuator with power requirements beyond direct GPIO drive
- relay gives isolation and safer control path
- wiring and power design remain clean and robust

### Why MQTT discovery
- Home Assistant integrates natively with MQTT discovery
- entity onboarding is automatic and maintainable
- eliminates static YAML definitions for each device

## 6. Entity model

### Switch
- `valve`

### Sensors
- `meter_total`
- `meter_flow`
- `device_status`
- `fault_state`

### Binary sensor
- `fault`

### Availability
- `watercontrol/<device_id>/availability`

## 7. Topic naming strategy

```text
watercontrol/<device_id>/
```

Examples:

```text
watercontrol/esp32s3/valve/set
watercontrol/esp32s3/valve/state
watercontrol/esp32s3/meter/total
watercontrol/esp32s3/meter/flow
watercontrol/esp32s3/availability
```

## 8. Risks and mitigations

### RS485 protocol mismatch
- mitigate with protocol decoding phase and meter documentation review

### Invalid relay control
- mitigate with safe defaults and explicit command validation

### Wi‑Fi provisioning failure
- mitigate with AP fallback and NVS storage

### Home Assistant entity mismatch
- mitigate with fixed device_id and consistent discovery payloads

## 9. Validation and remaining hardware integration

1. Validate the N16R8-U wiring and power design on physical hardware; the pin map has passed schematic/netlist review.
2. Test the existing RS485, valve, MQTT, provisioning and OTA components together.
3. Verify relay levels during power-up, reset and brown-out.
4. Validate the implemented GPIO7/GPIO8 feedback comparison and implement the GPIO15 provisioning button if required.
5. Validate telemetry and command handling in the real installation.

## 10. Expected outcome

The final solution is a maintainable ESP32-S3 firmware that can be installed in the field, monitor water consumption, safely control a valve, and expose data and commands in Home Assistant through a clean MQTT model with discovery.
