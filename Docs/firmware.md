# WaterControl — firmware

[← README](../README.md) · [Hardware](hardware.md) · [Schematics](schematics.md) · [Firmware](firmware.md) · [Home Assistant](home-assistant.md) · [Development](development.md)

Architecture, components, state machines, leak protection, status LED, flash layout, OTA and tests.
Component-level notes: [`Firmware/README.md`](../Firmware/README.md) and [`Firmware/docs/`](../Firmware/docs).

**Platform:** ESP-IDF 6.1 · target `esp32s3` · C++ with RAII · Flash 16 MB DIO 80 MHz ·
PSRAM 8 MB Octal 80 MHz · console on UART0 115200 baud (USB Serial/JTAG as secondary).

## Architecture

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

## Components

| Component | Layer | Responsibility |
|---|---|---|
| [`wc_raii`](../Firmware/components/wc_raii) | infrastructure | RAII wrappers: `Mutex`, `Lock`, `BinarySemaphore`, `GpioOut`, `GpioIn`, `UartPort` |
| [`config_store`](../Firmware/components/config_store) | infrastructure | persistent `WaterControlSettings` in NVS |
| [`meter_panda`](../Firmware/components/meter_panda) | hardware | Modbus RTU master (FC 0x03) for the Panda PWM-S, 2400 8E1 factory default or 9600 8N1 |
| [`valve_3point`](../Firmware/components/valve_3point) | hardware | 3-point valve with structural interlock, travel timing, filtered dual feedback, anti-seize exercise |
| [`status_led`](../Firmware/components/status_led) | hardware | WS2812B diagnostic patterns with priorities |
| [`leak_guard`](../Firmware/components/leak_guard) | logic | leak detection: continuous flow, volume limit, meter silence |
| [`wifi_manager`](../Firmware/components/wifi_manager) | network | STA with retry budget and recovery AP |
| [`provisioning`](../Firmware/components/provisioning) | network | configuration web portal (user `admin` + device password) and firmware upload |
| [`ha_mqtt`](../Firmware/components/ha_mqtt) | network | MQTT client, availability/LWT, Home Assistant discovery |
| [`ota_update`](../Firmware/components/ota_update) | network | OTA from manifest, URL or upload; image confirmation and rollback |

**Conventions** — every component exposes a static factory returning `std::unique_ptr` (exceptions are
disabled in ESP-IDF, so constructors never fail); resources are acquired in `create()`/`configure()`
and released in the destructor; logging only through `ESP_LOGx`.

## Boot sequence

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

## Valve state machine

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

## Valve exercise (anti-seize)

A ball valve that stays open for months can seize with scale, and fail on the day it must close.
WaterControl exercises it periodically, **without ever shutting off the water**:

```mermaid
sequenceDiagram
    participant S as Scheduler (main)
    participant V as valve_3point
    participant M as Aux micro-switch
    S->>V: exercise() (valve open, feedback OK, no alarm, water still for 60 min)
    V->>V: partial close (max 5 s)
    M-->>V: switches below ~80 % opening
    Note over V: switched = the ball moved (ok)<br/>no switch = valve seized
    V->>V: full reopen (ordinary open manoeuvre)
```

| Item | Behaviour |
|---|---|
| Interval | every **14 days** by default, `0` = off, up to 90 (portal: *Valvola → Esercizio anti-blocco*) |
| When | in the first **quiet period**: meter online and flow below the leak threshold for 60 minutes. The device has no clock, so this replaces "at night"; a reboot restarts the count |
| Preconditions | valve `Open`, two-input feedback stable on the open side, no leak alarm, no reboot or command pending, no OTA running |
| Partial close | stops as soon as the micro-switch is stable on the *not open* side, or after 5 s (`exercise_close_max_ms`): the ball stays above ~50 % |
| Result | `ok` → movement proven; `seized` → **Valvola bloccata** alarm in Home Assistant and red LED (`Fault` pattern, below a leak alarm). A sensor fault during the cycle gives `aborted`, never `seized` |
| Reopen | after `ok`: ordinary open confirmed by the micro-switch. After `seized` or a sensor fault the micro-switch is not trusted: **timed reopen for the whole travel** and state `unknown` (a stuck switch must never leave the valve half closed and reported open) |
| `seized` persistence | saved in NVS (`vlv_seized`) and restored at boot, like the leak alarm; the scheduler does not repeat the exercise on its own while it is set |
| Clearing `seized` | a later successful exercise (manual button), or any full manoeuvre in which the micro-switch changes side |
| Safety | **any close request**, forced (leak alarm) or ordinary, **aborts the exercise immediately**; a forced close runs at once |
| Retry | an exercise that is discarded or aborted is retried after 10 minutes; a completed one (`ok`/`seized`) waits the full interval |
| Manual run | Home Assistant button **Esercita valvola**: valve, feedback and alarm preconditions only (no quiet-period check) |
| Upgrade note | existing devices get the default of 14 days after the update; set 0 in the portal to keep it off |

## Leak protection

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

## Status LED codes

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

Full timing tables and priorities: [`Firmware/docs/status_led.md`](../Firmware/docs/status_led.md).

## Flash layout and OTA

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

Details: [`Firmware/docs/OTA.md`](../Firmware/docs/OTA.md).

## Testing

| Level | Where | What |
|---|---|---|
| Host unit / regression | [`Firmware/tests/host`](../Firmware/tests/host) — `tests\host\run.cmd` (`--asan` optional) | valve logic and concurrency, feedback filter, interlock, command queue, config store, MQTT identity/teardown, OTA, provisioning handlers and input validation, Wi-Fi lifecycle, RAII lifecycle, parser fuzzing |
| Discovery contract | `tests/host/check_discovery.py`, `check_mqtt_identity.py` | MQTT discovery payloads must stay consistent — update with every discovery change |
| Hardware design | KiCad ERC + DRC with schematic parity | 0 / 0 / 0 required before ordering |
| Bench and field | [`Firmware/docs/testing.md`](../Firmware/docs/testing.md), field-test procedure | relays, feedback, RS485, leak alarm, broker loss, OTA install and rollback |
