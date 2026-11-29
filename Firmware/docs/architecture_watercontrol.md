# Architettura WaterControl

**Hardware di riferimento:** Waveshare ESP32-S3-DEV-KIT-N16R8-U, SKU 34549,
con modulo WROOM-1U-N16R8 (16 MB Flash Quad SPI, 8 MB PSRAM Octal, antenna esterna).
La [mappa hardware](hardware.md) è il riferimento per GPIO e contatti fisici.
Il LED integrato usa GPIO38; GPIO7/GPIO8 sono entrambi gestiti; solo GPIO15 resta una predisposizione non ancora gestita.

## Obiettivo

Il firmware gestisce un sistema composto da:

- contatore idrico via RS485
- valvola idraulica pilotata da relè
- Waveshare ESP32-S3-DEV-KIT-N16R8-U come unità di controllo
- MQTT discovery verso Home Assistant
- captive portal per la prima configurazione Wi‑Fi

## Componenti software principali

- `main/main.cpp`: inizializzazione, costanti GPIO e collegamento dei componenti.
- `wc_raii`, `config_store`: risorse hardware e persistenza NVS.
- `meter_panda`: Modbus RTU Panda PWM-S su UART2/RS485.
- `valve_3point`: relè K1/K2 e feedback GPIO7.
- `status_led`: WS2812B integrato su GPIO38.
- `leak_guard`: rilevamento perdite.
- `wifi_manager`, `provisioning`: rete e portale di configurazione.
- `ha_mqtt`: telemetria, comandi e discovery Home Assistant.
- `ota_update`: aggiornamenti firmware via rete.

Dettagli: [indice componenti](../components/README.md).

## Principi RAII applicati

- ogni risorsa hardware è chiusa in un wrapper o in un oggetto di lifetime chiaro
- la configurazione si mantiene in un oggetto dedicato
- il sistema usa oggetti con initializzazione completa e cleanup deterministico
- nessuna risorsa di sistema è lasciata a scope globale senza ownership chiaro

## Topology logica

```text
Home Assistant
      |
      v
MQTT Broker
      |
      v
ESP32-S3 WaterControl
  |-- RS485 --> contatore acqua
  |-- GPIO --> relè --> valvola
  |-- Wi-Fi AP/STA --> captive portal + configurazione
  `-- MQTT discovery --> sensor/switch/availability
```

## Topic MQTT

Prefix applicativo consigliato:

```text
watercontrol/<device_id>/
```

Esempi:

```text
watercontrol/esp32s3/valve/set
watercontrol/esp32s3/valve/state
watercontrol/esp32s3/meter/total
watercontrol/esp32s3/meter/flow
watercontrol/esp32s3/availability
```

## Discovery Home Assistant

Entity consigliate:

- switch: valvola
- sensor: consumo totale
- sensor: flusso istantaneo
- binary_sensor: allarme / fault
- sensor: stato dispositivo

## Regole di sviluppo

- usare componenti separati per responsabilità distinte
- usare struttura RAII per lifecycle del sistema
- mantenere le configurazioni fuori dal codice hardcoded
- mantenere topic e object_id coerenti con il device_id
