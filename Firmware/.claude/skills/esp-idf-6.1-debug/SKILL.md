---
name: esp-idf-6.1-debug
description: Diagnosi di problemi specifici di ESP-IDF 6.1.x su WaterControl (esp32s3, PSRAM Octal, UART2/RS485, Wi-Fi/MQTT): build, runtime, monitor seriale.
---

# Skill: ESP-IDF 6.1 Debug

Scheda: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**, ESP-IDF 6.1. Consultare `docs/hardware.md`.

## Scopo
Questa skill supporta il debug di applicazioni ESP-IDF 6.1.x con attenzione a UART/RS485, LED RMT, memorie e runtime sulla Waveshare N16R8-U.

## Workflow di diagnostica

1. Verificare il target in `build/config/sdkconfig.h` (`CONFIG_IDF_TARGET "esp32s3"`);
   `set-target` solo se errato, perche' rigenera `sdkconfig`.
2. Build (PowerShell, ESP-IDF 6.1 attivato) e test host:
   ```powershell
   . "C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1"
   idf.py build
   ```
   `idf.py fullclean` solo con cache di build sospetta.
3. Monitor seriale:
   ```bash
   idf.py monitor
   ```
4. Controllare la causa reale prima della fix: UART/RS485, GPIO, LED RMT, memorie, timing o parsing Modbus.

## Aree da verificare
- `main/main.cpp`
- `components/` e `docs/hardware.md`
- `sdkconfig.defaults`
- `CMakeLists.txt`

## Problemi tipici in 6.1
- target errato o build cache vecchia
- PSRAM non riconosciuta: controllare N16R8-U, configurazione Octal e alimentazione
- Modbus non riceve risposte valide: controllare UART2, cablaggio e configurazione
- console non visibile: identificare il percorso COM CH343P/UART0 o USB nativa

## Regole
- usare `ESP_LOG*` per logging
- preferire modifiche piccole e verificabili
- verificare sempre il comportamento reale con build + monitor
- non cambiare architettura senza prima confermare la causa root
