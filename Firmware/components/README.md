# Components

Piattaforma: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**, ESP-IDF 6.1.
Le assegnazioni effettive sono in `main/main.cpp` e nella [mappa hardware](../docs/hardware.md).
GPIO7/GPIO8 sono gestiti da `valve_3point`; GPIO15 resta cablato ma non implementato.

Componenti software del progetto WaterControl.

## Infrastruttura

- `wc_raii`: wrapper RAII condivisi (Mutex, Lock, BinarySemaphore, GpioOut, GpioIn, UartPort)
- `config_store`: persistenza configurazione su NVS + `WaterControlSettings`

## Hardware

- `meter_panda`: master Modbus RTU per contatore ultrasonico Panda PWM-S su RS485
- `valve_3point`: valvola motorizzata a 3 punti (Caleffi 644248) con interlock strutturale
- `status_led`: WS2812B integrato nella Waveshare N16R8-U su GPIO38, driver RMT e pattern diagnostici

## Logica

- `leak_guard`: rilevamento perdite (flusso continuo, volume eccessivo, contatore muto)
- `ota_update`: aggiornamento firmware OTA con rollback (manifest, URL diretto, upload web)

## Rete

- `wifi_manager`: STA con fallback ad access point
- `ha_mqtt`: client MQTT + discovery Home Assistant
- `provisioning`: server HTTP di configurazione e upload firmware

## Convenzioni

- ogni componente ha `CMakeLists.txt` e header/sorgente
- i componenti C++ usano RAII: la risorsa si acquisisce in `create()`/`configure()`
  e si rilascia nel distruttore
- costruzione tramite factory statica che ritorna `std::unique_ptr` (le eccezioni
  sono disabilitate in ESP-IDF, quindi niente costruttori che lanciano)
- i componenti sono indipendenti: la logica non dipende dall'hardware ma da callback
