# WaterControl — Home Assistant integration

[← README](../README.md) · [Hardware](hardware.md) · [Schematics](schematics.md) · [Firmware](firmware.md) · [Home Assistant](home-assistant.md) · [Development](development.md)

MQTT discovery, entities, topics and the first configuration of the device.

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
| Exercise valve now | `button` | Esercita valvola | — | `valve/exercise/run` |
| Acknowledge alarm | `button` | Riconosci allarme | — | `leak/ack` |
| Leak protection | `switch` | Protezione perdite | `leak/enabled` | `leak/enable` |
| Automatic shut-off | `switch` | Chiusura automatica perdite | `leak/auto_close` | `leak/auto_close/set` |
| Firmware | `update` | Firmware | `ota/state` | `ota/set` |

**Alarms**

| Entity | Type | Name in HA | Topic |
|---|---|---|---|
| Leak alarm | `binary_sensor` | Allarme perdita | `leak/alarm` |
| Valve feedback fault | `binary_sensor` | Anomalia feedback valvola | `valve/feedback_fault` |
| Valve seized | `binary_sensor` | Valvola bloccata | `valve/seized` |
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
dropped MQTT messages, meter read errors, OTA status, last valve exercise result
(`valve/exercise`: `never`, `running`, `ok`, `seized`, `aborted`).

During an exercise the valve entity briefly shows `closing` then `opening`. Automations that react to
`closing` can ignore it with a condition on the **Esito esercizio valvola** sensor being `running`.

Full review of discovery, availability and command handling:
[`Firmware/docs/MQTT_HA_REVIEW_2026-09-06.md`](../Firmware/docs/MQTT_HA_REVIEW_2026-09-06.md).

## First configuration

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
