# Handoff - WaterControl

## Stato al 26 ottobre 2026 e ripresa

### Dove siamo
- Revisione pre-collaudo completata con sei revisori indipendenti; resoconto,
  correzioni, rischi residui, checklist al banco e automazioni HA in
  [REVIEW_PRECOLLAUDO_2026-10-25.md](REVIEW_PRECOLLAUDO_2026-10-25.md).
- 21 correzioni applicate (allarme perdita persistente in NVS, otadata non
  riscritto dopo upload fallito, versione in `CMakeLists.txt`, contatore RS485,
  margine di chiusura, Wi-Fi, socket del portale, auto-suspend flash spento...).
- Verifiche: `idf.py build` senza warning (73 % libero nello slot),
  `tests\host\run.cmd` e `--asan` superati.
- 26/10: chiusura automatica perdite attivabile da Home Assistant (switch
  `Chiusura automatica perdite`, commit `a631fd9`).
- Tutto unito in `main` (fast-forward) e pushato il 26/10; il collaudo parte
  da `main`. Il branch `precollaudo-2026-10-25` e' ormai identico a `main`.
- `.claude/`: nuovi agenti `ha-mqtt-integration-expert`, `ota-expert`; nuove
  skill `ha-mqtt-integration`, `ha-field-test`, `ota-review`, `ota-release`;
  skill di build/debug corrette.

### Decisioni aperte
1. **Password del portale ricavabile** - *rinviata a dopo il collaudo* (scelta
   del 26/10: prima testare tutto sull'hardware).
   - Oggi: password del portale `wc-` + ultime 6 cifre del MAC
     (`config_store.cpp`, chiave `adm_pass` mai scritta dal portale); il MAC e'
     leggibile da SSID dell'AP (`WaterControl-Setup-<MAC>`), hostname DHCP e
     topic MQTT. PSK dell'AP fissa `watercontrol` per tutti
     (`wifi_manager.hpp`). Il portale gira sempre, anche in LAN, e `/update`
     accetta firmware non firmato.
   - Rischio: chi e' in LAN o in portata dell'AP ricava la password e carica un
     firmware arbitrario (controllo totale della valvola).
   - Proposta: password casuale di 12 caratteri al primo avvio
     (`esp_fill_random`), salvata in `adm_pass` e stampata in seriale; campo
     `apass` nel portale (minimo 8 caratteri); stessa password come PSK
     dell'AP; i dispositivi gia' installati senza `adm_pass` restano sulla
     password derivata dal MAC finche' non la cambiano.
   - Da decidere: recupero password persa con pulsante GPIO15 all'avvio
     (rigenera e ristampa in seriale) oppure solo `idf.py erase-flash` via USB
     (perde tutta la configurazione).
   - File coinvolti: `config_store`, `provisioning`, `wifi_manager`, test
     `config_store_test` / `provisioning_handler_test`.
   - Restano fuori, da trattare a parte: MQTT in chiaro, OTA via MQTT da URL
     arbitrario, Secure Boot / firma delle immagini.
2. ~~Chiusura automatica disattivata di default~~ **Risolta il 26/10**: il
   default resta `lk_close=0`, ma si attiva/disattiva dallo switch HA
   `Chiusura automatica perdite` (`leak/auto_close/set`, salvato in NVS). Vale
   per gli allarmi successivi; per il collaudo attivarla da HA.

### Prossimi passi, in ordine
1. ~~Unire il branch `precollaudo-2026-10-25` a `main`~~ fatto il 26/10.
2. Collaudo completo (punti 3-7) da `main` con la password attuale; la
   password del portale (decisione 1) si implementa dopo il collaudo.
3. Banco, **prima di inserire la devkit**: misurare TXD del modulo RS485 (rete
   GPIO18) a riposo, deve essere ~3,3 V e non 5 V; PE (J2.3) collegato al nero
   del contatore; nessuna continuita' GND-GNDPWR.
4. Prima accensione con `idf.py -p COMx flash monitor` (porta CH343) seguendo
   la checklist della revisione: lettura registri del contatore, stati UART,
   minimi di stack, GPIO5/6 fermi durante reset e flash.
5. Cronometrare la corsa reale della valvola a 24 VAC/50 Hz (decide se 10+3 s
   bastano).
6. Prova chiave: allarme perdita attivo, togliere i 12 V, riaccendere: l'allarme
   deve esserci ancora e la valvola non deve riaprirsi.
7. Collaudo con HA e OTA: skill `ha-field-test` e `ota-release`.

### Ripresa rapida
```powershell
. "C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1"
idf.py build
cmd /c tests\host\run.cmd
```
La versione del firmware si cambia in `CMakeLists.txt` (`PROJECT_VER`), non in
`sdkconfig.defaults`. `sdkconfig` e' git-ignored ed e' gia' allineato ai nuovi
defaults (auto-suspend spento, `LWIP_MAX_SOCKETS=16`).

## Piattaforma di riferimento

**Waveshare ESP32-S3-DEV-KIT-N16R8-U (SKU 34549)**, con modulo
**ESP32-S3-WROOM-1U-N16R8**, antenna esterna, 16 MB Flash Quad SPI e 8 MB PSRAM Octal.
Il firmware usa ESP-IDF 6.1 e target `esp32s3`. La scheda portante KiCad
`C:/Lavori/PCB/WaterControl-PCB` ospita la devkit completa come U1.

La [mappa hardware](hardware.md) è il riferimento di cablaggio; la
[verifica pin](ESP32-S3/Waweshare/Verifica_pin_WaterControl_2026-09-10.md)
documenta il confronto fra firmware, schematico ufficiale e netlist KiCad.

## Collegamenti e stato di implementazione

| Funzione | Assegnazione | Stato |
|---|---|---|
| K1 direzione / K2 abilitazione | GPIO5/P1.5 e GPIO6/P1.6, tramite ULN2003A | Implementati |
| Feedback ausiliario valvola | GPIO7/P1.7, attivo basso | Implementato |
| Panda PWM-S via Waveshare TTL TO RS485 (C) | UART2 TX GPIO17/P1.10 verso RXD, RX GPIO18/P1.11 da TXD | Implementato; DE/RE non assegnato |
| LED WS2812B integrato | GPIO38/P2.10, driver RMT | Implementato; nessun LED esterno necessario |
| Feedback complementare | GPIO8/P1.12 | Implementato, confronto filtrato con GPIO7 |
| Pulsante provisioning | GPIO15/P1.8 | Cablato, non gestito dal firmware |

GPIO35/36/37 sono riservati alla PSRAM. GPIO19/20 sono condivisi con USB nativa;
GPIO43/44 con CH343P/UART0. GPIO4 è libero; GPIO38 è occupato dal LED.
La valvola di riferimento è Caleffi 644248, con corsa configurata a 10 s.

## Componenti software attuali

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

## Configurazione

I GPIO sono definiti in `main/main.cpp`. I valori di rete, broker e parametri
applicativi sono gestiti dal portale e da `config_store` su NVS.
`.env.example` è solo un promemoria: non viene letto automaticamente dal firmware.
I defaults di build sono in `sdkconfig.defaults`, la configurazione effettiva in
`sdkconfig`; `partitions.csv` prevede due slot OTA da 4 MiB nella Flash da 16 MB.

La USB-C della Waveshare comprende CH343P/UART0 e USB nativa tramite hub CH334F.
La console principale è UART0 a 115200 baud, la secondaria USB Serial/JTAG.

## Integrazione e verifiche successive

Telemetria e comandi usano il prefisso `watercontrol/<device_id>/` e discovery
Home Assistant gestita da `ha_mqtt`. Per topic e payload effettivi consultare
`components/ha_mqtt/ha_mqtt.cpp`, evitando esempi di componenti precedenti.

La disponibilità dei pin è stata verificata su documentazione e schema.
Restano le prove fisiche di alimentazione, reset, relè, feedback, RS485 e
integrazione completa; GPIO7/GPIO8 sono gestiti, mentre GPIO15 richiede ulteriore implementazione.
Usare [testing.md](testing.md) per il collaudo e [OTA.md](OTA.md) per gli aggiornamenti.

## Riferimenti

- [README principale](../README.md)
- [Hardware e collegamenti](hardware.md)
- [Firmware](firmware.md)
- [Architettura](architecture.md)
- [Codici LED](status_led.md)
