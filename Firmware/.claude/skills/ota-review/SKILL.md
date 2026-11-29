---
name: ota-review
description: Revisione e validazione del codice OTA di WaterControl (components/ota_update, upload dal portale, criterio di conferma e rollback in main.cpp, partitions.csv). Usare dopo ogni modifica a questi file e prima di un rilascio.
---

# Skill: OTA Review

## Scopo
Garantire che ogni percorso di aggiornamento (manifest, URL, browser) termini in
uno di due stati sicuri: nuova immagine confermata oppure immagine precedente
ancora avviabile, senza riavvii a meta' manovra della valvola.

## Workflow

1. **Percorsi**: per ciascun innesco tracciare begin -> write -> end ->
   set_boot_partition -> RebootGuard -> restart, e ogni ramo d'errore
   (abort, sessione liberata, stato `Failed` pubblicato).
2. **Partizioni**: `partitions.csv` e `sdkconfig.defaults` coerenti
   (16 MB, due slot 4 MiB, `CONFIG_PARTITION_TABLE_CUSTOM`). Dopo `idf.py build`
   leggere il margine libero dello slot nel riepilogo.
3. **Rollback**: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`; criterio pieno,
   ridotto e timeout in `main.cpp`; conferma manuale via `ota/set CONFIRM` e
   `POST /confirm` del portale.
4. **Sicurezza**: con `CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP=y` e senza firma
   dell'app, chiunque raggiunga broker o portale autenticato puo' installare
   firmware: verificare autenticazione MQTT, password e CSRF del portale,
   limiti su URL e dimensioni (vedi `docs/OTA.md` sezione 10).
5. **Test host**:
   ```cmd
   tests\host\run.cmd
   tests\host\run.cmd --asan
   ```
   `ota_test` copre sessione, scadenze e guard; `provisioning_handler_test` copre
   upload multipart e `/confirm`; `parser_fuzz_test` il manifest.
6. **Build**: `idf.py build` (ESP-IDF 6.1 attivato) senza nuovi warning.

## Regole
- Mai `esp_restart()` diretto nei percorsi OTA: sempre tramite `RebootGuard`.
- Mai tenere un mutex durante `esp_ota_write`, read HTTP o handshake TLS.
- Ogni nuovo ramo d'errore deve chiamare `esp_ota_abort` o `esp_https_ota_abort`.
- Cambiare `partitions.csv` richiede `idf.py erase-flash`: va dichiarato nel
  changelog e in `docs/OTA.md`.
