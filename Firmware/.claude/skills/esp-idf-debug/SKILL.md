---
name: esp-idf-debug
description: Diagnosi di problemi build/runtime di WaterControl: log seriale, RS485/Modbus, GPIO relè e feedback, LED RMT, console UART0/USB, reset e panic.
---

# Skill: ESP-IDF Debug

Scheda: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**, ESP-IDF 6.1. Consultare `docs/hardware.md`.

## Scopo
Questa skill aiuta a individuare e risolvere problemi di build, runtime, RS485, GPIO e console USB/UART e monitor seriale in progetti ESP-IDF.

## Workflow di diagnosi

1. Verificare il target in `build/config/sdkconfig.h` (`CONFIG_IDF_TARGET "esp32s3"`);
   `set-target` solo se errato, perche' rigenera `sdkconfig`.
2. Build (PowerShell, ESP-IDF 6.1 attivato) e test host:
   ```powershell
   . "C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1"
   idf.py build
   ```
   `idf.py fullclean` solo con cache di build sospetta.
3. Aprire il monitor:
   ```bash
   idf.py monitor
   ```
4. Controllare se il problema è in: UART/RS485, GPIO, LED RMT, memorie, timing o parsing Modbus.

## Aree da controllare
- `main/main.cpp` per inizializzazione e flusso applicativo
- `components/meter_panda/`, `components/valve_3point/` e `components/status_led/`
- `sdkconfig.defaults` per eventuali opzioni mancanti o disattivate
- `CMakeLists.txt` e `main/CMakeLists.txt` per dipendenze e component registration

## Errori comuni
- target sbagliato (`esp32` invece di `esp32s3`)
- PSRAM configurata Quad invece di Octal, o Flash di capacità errata
- TX/RX del transceiver invertiti o parametri Modbus errati
- porta COM non corrispondente al percorso CH343P/UART0 o USB nativa selezionato

## Regole di debug
- Preferire `ESP_LOGI`, `ESP_LOGW`, `ESP_LOGE` per avere output strutturato.
- Identificare il percorso console e verificare la mappa GPIO prima di correggere la logica.
- Fare sempre una modifica minima e verificare il comportamento reale con build/monitor.
