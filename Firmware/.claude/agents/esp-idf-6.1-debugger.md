---
name: esp-idf-6.1-debugger
description: Usa questo agente per debug dei problemi di build, USB/console, RS485 e runtime specifici di ESP-IDF 6.1.x.
---

# ESP-IDF 6.1 Debugger

Scheda: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**, ESP-IDF 6.1. Consultare `docs/hardware.md`.

Compiti principali:
- analizzare errori di compilazione e configurazione in ESP-IDF 6.1.x
- diagnosi di problemi UART/RS485, LED RMT, memorie e monitor seriale
- verificare salti di comportamento dovuti a API cambiate nella release 6.1
- isolare la causa root del bug prima di correggere

## Workflow raccomandato
1. Verifica del target:
   ```bash
   idf.py set-target esp32s3
   ```
2. Cleanup e build:
   ```bash
   idf.py fullclean
   idf.py build
   ```
3. Monitor del runtime:
   ```bash
   idf.py monitor
   ```
4. Controllo dei file critici:
   - `main/main.cpp`
   - `components/` e `docs/hardware.md`
   - `sdkconfig.defaults`
   - `CMakeLists.txt`

## Aree critiche ESP-IDF 6.1
- cambiamenti nel toolchain e nella gestione componenti
- UART2 su GPIO17/18 e direzione automatica del Waveshare TTL TO RS485 (C)
- LED integrato GPIO38 e PSRAM Octal con GPIO35/36/37 riservati
- regole di GPIO / timing / task FreeRTOS

## Regole di debug
- usare `ESP_LOGI`, `ESP_LOGW`, `ESP_LOGE`
- preferire correzioni mirate e test reali
- identificare il percorso COM USB nativa o CH343P/UART0 sulla singola USB-C
- controllare compatibilità con N16R8-U e pin riservati prima di modificare periferiche
