# Claude Code local configuration

WaterControl usa **Waveshare ESP32-S3-DEV-KIT-N16R8-U (SKU 34549)**, con
WROOM-1U-N16R8, 16 MB Flash Quad SPI, 8 MB PSRAM Octal e antenna esterna.
ESP-IDF 6.1, target `esp32s3`. Riferimento hardware: `docs/hardware.md`.
- K1/K2: GPIO5/6; feedback ausiliario: GPIO7 attivo basso.
- UART2/RS485: TX GPIO17 verso RXD, RX GPIO18 da TXD; DE/RE non assegnato.
- LED WS2812B integrato: GPIO38, driver RMT; GPIO4 libero.
- GPIO7/GPIO8: lettura e confronto filtrato; GPIO15: cablato, non ancora gestito.
- GPIO35/36/37 riservati PSRAM; GPIO19/20 condivisi USB; GPIO43/44 console UART0.

## Comandi principali

```bash
idf.py build
idf.py -p COM<X> flash monitor
```

## Note critiche
- Il target deve essere `esp32s3`.
- Il target è già configurato; `set-target` rigenera la configurazione e non serve per ogni build.
- La singola USB-C usa CH334F con CH343P/UART0 e USB nativa; identificare la porta COM.
- GPIO e valori di memoria devono restare coerenti con `docs/hardware.md`.
- Il firmware usa Wi-Fi/MQTT; non richiede tastiera USB HID o servizio BLE GATT.

## Struttura rilevante
- `main/` : applicazione principale
- `components/` : `meter_panda`, `valve_3point`, `status_led`, `leak_guard`, rete, NVS e OTA
- `sdkconfig.defaults` : configurazione base del firmware
- `README.md` : documentazione del progetto

## Standard di modifica
- Preferire piccoli cambiamenti localizzati.
- Mantenere compatibilità con ESP-IDF 6.1.x e target `esp32s3`.
- Usare `ESP_LOGI`, `ESP_LOGW`, `ESP_LOGE` invece di `printf` per debugging.
- Per modifiche USB/console verificare prima i collegamenti onboard e lo `sdkconfig` effettivo.
- Preferire progettazione RAII per risorse hardware e task in C++.

## Skill disponibili
- `esp-idf-build`: compila, pulisce e valida il firmware
- `esp-idf-debug`: analizza problemi di runtime, seriale, RS485, GPIO e console
- `esp-idf-6.1-build`: build e validazione compatibile con ESP-IDF 6.1.x
- `esp-idf-6.1-debug`: diagnosi di problemi build/runtime su ESP-IDF 6.1
- `esp-idf-raii-design`: progettazione RAII per risorse hardware e task
- `esp-idf-raii-debug`: debugging di ownership, lifecycle e cleanup
- `ha-mqtt-integration`: revisione e validazione di discovery, topic e comandi Home Assistant
- `ha-field-test`: collaudo al banco e sul campo con broker MQTT e Home Assistant reali
- `ota-review`: revisione di aggiornamento, conferma e rollback OTA
- `ota-release`: preparazione di un rilascio OTA e collaudo di installazione/rollback

## Test host
`tests\host\run.cmd` (cmd, dalla root; `--asan` opzionale). Ogni modifica a
discovery MQTT aggiorna anche `tests/host/check_discovery.py`.

## Agent disponibili
- `esp-idf-architect`: architettura del progetto e design delle modifiche
- `esp-idf-debugger`: debug, diagnostica e fix di build/runtime
- `esp-idf-6.1-architect`: architettura e compatibilità con ESP-IDF 6.1.x
- `esp-idf-6.1-debugger`: debugging specifico per ESP-IDF 6.1
- `esp-idf-raii-architect`: progettazione di classi e risorse in stile RAII
- `esp-idf-raii-debugger`: debug di lifetime, cleanup e ownership in C++
- `ha-mqtt-integration-expert`: integrazione MQTT con Home Assistant (discovery, availability, comandi, update)
- `ota-expert`: aggiornamento OTA, conferma immagine, rollback e riavvio protetto
