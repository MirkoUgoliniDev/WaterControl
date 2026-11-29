# Revisione pre-collaudo — 25 ottobre 2026

Sei revisioni indipendenti, in sola lettura, prima del collaudo su hardware:
logica di sicurezza (valvola, protezione perdite), integrazione MQTT/Home
Assistant (verificata sul sorgente `home-assistant/core` branch `dev`), OTA
(verificata sul sorgente ESP-IDF 6.1), concorrenza/memoria, lettura RS485 e
coerenza hardware (verificata sul manuale Panda e sulla netlist KiCad),
provisioning e sicurezza. Le revisioni precedenti in `docs/` sono state
trattate come ipotesi e riverificate. Ogni segnalazione e' stata ricontrollata
nel codice prima di correggerla.

## Esito

Nessun percorso apre la valvola senza comando, nessun OPEN prevale su un
allarme, nessuna combinazione di rele' cortocircuita il motore (APRI/CHIUDI sono
i due poli di K1). Nessun deadlock nell'ordine dei lock. Restano due decisioni
aperte (vedi sotto) e una serie di verifiche da fare al banco.

## Correzioni

| # | Gravita' | Problema | Correzione |
|---|---|---|---|
| 1 | Alta | L'allarme perdita viveva solo in RAM: un black-out, brownout, panic o reset del watchdog lo cancellava. HA riceveva `leak/alarm=OFF`, l'interblocco OPEN spariva e con `vlv_boot=1` la valvola si riapriva sulla tubazione rotta (trovato da due revisori indipendenti) | Chiave NVS `lk_latch` scritta al cambio di stato dal ciclo principale, cancellata all'acknowledge; ripristino all'avvio prima di `vlv_boot` con `LeakGuard::restore_alarm()`; con chiusura automatica configurata si ripete la chiusura forzata |
| 2 | Alta | Ogni upload fallito/interrotto dal browser riscriveva otadata sulla partizione in esecuzione in stato NEW: al riavvio successivo il firmware buono ripartiva in pending verify, senza rollback possibile, con OTA e `/save` bloccati | `restore_boot_partition()` non tocca otadata se il boot punta gia' all'immagine in esecuzione |
| 3 | Alta (processo) | La versione era in `sdkconfig.defaults`, che con `sdkconfig` gia' presente non viene riletto: il `.bin` usciva con la vecchia versione e HA riproponeva l'aggiornamento all'infinito | `set(PROJECT_VER ...)` in `CMakeLists.txt`; `OTA.md` e skill aggiornati |
| 4 | Alta | Timeout di risposta del contatore 800 ms: a 2400 baud con pause di 4 ms fra i byte la risposta dura ~490 ms e il driver UART consegna i byte solo a fine frame; restavano ~265 ms per la latenza del contatore, non dichiarata dal manuale | `response_timeout_ms = 1500`; la finestra di silenzio si ricalcola da sola (371 s di default) |
| 5 | Media | Flash auto-suspend attivo su un chip non verificato: IDF 6.1 lo supporta solo su XM25xxD/GD25QxxE/FM25Q32 e avverte di crash e di TWDT con il Wi-Fi | Disattivato (default IDF); `ESP_SYSTEM_IN_IRAM` torna a `y` |
| 6 | Media | Chiusura terminata esattamente a `travel_ms` (10 s): con motore sincrono a 50 Hz la corsa puo' durare ~12 s, la sfera restava prima del finecorsa e un CLOSE successivo era scartato come "gia' chiusa" | `ValveConfig::close_margin_ms = 3000`, validato contro `timeout_ms` |
| 7 | Media | Retry Wi-Fi dopo il ripiego AP ogni 10 minuti, con 6 tentativi a raffica: dopo un riavvio del router HA restava senza controllo fino a 10 minuti (due revisori) | Un tentativo al minuto dopo il ripiego |
| 8 | Media | Il portale poteva occupare tutti i socket lwIP (7 sessioni + 3 interni su 10): MQTT non si riconnetteva, OTA non scaricava | `max_open_sockets = 4`, `CONFIG_LWIP_MAX_SOCKETS=16` (due revisori) |
| 9 | Media | Registro di stato del contatore letto come campo di bit: e' un float (manuale: `0x0000 0x4000` = allarme 2); HA mostrava `0x40000000` | Decodifica float, pubblicato come intero (`meter/status`); test sul frame d'esempio del manuale, CRC compreso |
| 10 | Media | A 9600 baud la parita' restava pari; il Panda a 9600 usa 8N1 | Parita' derivata dal baud |
| 11 | Media | Contatore in formato intero (CJ188): interi letti come float = denormali ~0, portata sempre nulla e perdita mai rilevata, senza allarme | Lettura scartata se portata o totale sono denormali o il totale e' negativo, con log dei registri |
| 12 | Media | Un byte spurio al cambio di direzione del bus faceva fallire ogni risposta | Scartati fino a 4 byte prima dell'indirizzo dello slave |
| 13 | Media | Un NaN in un campo secondario (pressione su esemplare senza sensore) faceva ripubblicare l'intero snapshot ogni secondo | Campi secondari non finiti saltati senza dichiarare fallita la pubblicazione |
| 14 | Media | Rollback rifiutato dal bootloader: verifica bloccata per sempre, anche a rete tornata | `OtaUpdater::rollback_pending()`; il ciclo principale riarma la verifica |
| 15 | Media | `pending_verify()` (mmap di otadata, cache congelata) chiamata 4 volte al secondo per tutta la vita del dispositivo | Interrogata una volta al secondo e solo finche' l'immagine non e' confermata |
| 16 | Bassa | In Fault anche il CLOSE era rifiutato, e con allarme attivo non si poteva fare `reset_fault`: la direzione sicura era negata durante una perdita senza chiusura automatica | CLOSE accettato in Fault, OPEN no |
| 17 | Bassa | Tre `return` anticipati di `app_main` su OOM lasciavano il dispositivo acceso e inerte | Riavvio |
| 18 | Bassa | `leak_volume` con `device_class water` e `measurement`: combinazione che HA dichiara impossibile (avviso a ogni avvio) | Senza `device_class` |
| 19 | Bassa | Sensori diagnostici fra quelli principali in HA | `ent_cat: diagnostic` su uptime, heap, blocchi, MQTT scartati, errori contatore, stato contatore, stato OTA |
| 20 | Igiene | `mqtt-capture.jsonl` versionato e obsoleto (valvola ancora `switch`) | Rimosso, in `.gitignore` |
| 21 | Doc | README valvola, password AP, URL manifest "impostabile dal portale", slot OTA 1920 KB, tabella topic incompleta | Corretti |

`.claude/`: nuovi agenti `ha-mqtt-integration-expert` e `ota-expert`, skill
`ha-mqtt-integration`, `ha-field-test`, `ota-review`, `ota-release`; le skill
di build non suggeriscono piu' `fullclean` + `set-target` a ogni build e non
citano TinyUSB/BLE/HID.

## Verifiche

- `tests\host\run.cmd` e `tests\host\run.cmd --asan`: superati, codice 0.
  Nuovi test: frame d'esempio del manuale Panda (valori, stato 2, CRC
  `4C 2B`), byte spurio in testa, contatore in formato intero, latch ripristinato
  (anche a sorveglianza spenta), persistenza `lk_latch` in NVS, upload fallito
  senza riscrittura di otadata, chiusura con margine, CLOSE in Fault, un solo
  tentativo STA per scatto dopo il ripiego, socket del portale, `leak_volume` e
  categorie diagnostiche nella discovery. Ognuno fallisce con il codice
  precedente.
- `idf.py build` (ESP-IDF 6.1): riuscita senza warning, immagine 0x111810
  byte, 73 % libero nello slot da 4 MiB. In `build/config/sdkconfig.h`:
  auto-suspend assente, `ESP_SYSTEM_IN_IRAM=1`, `LWIP_MAX_SOCKETS=16`; versione
  `1.0.0` nel descrittore dell'immagine.

## Decisioni aperte

1. **Password del portale ricavabile.** E' `wc-` + ultime 6 cifre del MAC, che
   compaiono nell'SSID dell'AP, nell'hostname e nei topic MQTT; la password
   WPA2 dell'AP e' `watercontrol` per tutti; il portale non permette di
   cambiarla. Chi e' in LAN o in portata radio dell'AP puo' caricare firmware
   non firmato. Proposta: password casuale al primo avvio (stampata in seriale),
   campo per cambiarla nel portale, stessa password come PSK dell'AP. Cambia la
   procedura di installazione, quindi non applicata senza conferma.
2. **Chiusura automatica disattivata di default** (`lk_close=0`): di default una
   perdita produce solo l'allarme. Per il collaudo impostarla e verificare nel
   log di avvio "autoclose si".
   *Aggiornamento 26/10:* il default resta 0; la chiusura automatica si
   attiva e disattiva anche da Home Assistant (switch `Chiusura automatica
   perdite`, salvato in NVS). Attivata con un allarme in corso vale solo per
   gli allarmi successivi.

## Rischi noti, non corretti

- Isteresi assente nella rilevazione: un solo campione sotto 0,05 m³/h azzera
  l'episodio; perdite intermittenti o vicine alla soglia possono non accumulare.
- Una chiusura che fallisce con micro alimentato termina `unknown` (solo un
  log), non `fault`; `closed` e' dichiarato da `not_open_side`, cioe' sotto
  l'80 % di apertura.
- Una chiusura di emergenza puo' attendere fino a 2 s di pausa fra manovre.
- Con riavvio OTA rinviato a lungo (allarme attivo) e `ota_url` configurato il
  manifest viene riletto ogni 60 s.
- Un `IP_EVENT_STA_GOT_IP` perso a coda eventi piena lascia la STA in
  Connecting (probabilita' bassa).
- OTA via MQTT da URL arbitrario, firmware non firmato, MQTT in chiaro: serve
  un broker con ACL (solo l'utente HA pubblica su `watercontrol/+/+/set`).
- Documentazione hardware: `hardware.md` e `docs/DCDC/info.txt` citano il Traco
  TDN 5-2411WI, il PCB monta il TEL 8-2411WI.

## Collaudo al banco

### Prima dell'accensione (multimetro, senza devkit)
1. 12 V su J1 con polarita' corretta; +5 V fra 4,9 e 5,1 V.
2. Nessuna continuita' fra GND e GNDPWR, ne' fra PE (J2.3) e GND.
3. **TXD del modulo RS485 (rete GPIO18) a riposo: deve essere ~3,3 V.** Se e'
   ~5 V fermarsi: il GPIO dell'ESP32-S3 non tollera 5 V (alimentare il lato TTL
   del modulo a 3,3 V o aggiungere un partitore).
4. Nero del contatore anche su PE (J2.3), oppure ponte J2.3–J2.5; terminazione
   120 Ω del modulo disattivata su cavo corto.

### Prima accensione (`idf.py -p COMx flash monitor`, porta CH343)
5. Flash 16 MB, PSRAM 8 MB, versione e stato OTA nel log.
6. `UART2 pronta: tx=17 rx=18 de/re=-1 2400 baud parity=2`.
7. `prima lettura, registri grezzi`: `reg[2..3]` deve dare il totale del
   display; `reg[8..9]=0x0000 0x0000` nessun allarme. Poi una riga ogni 10 s.
   Errori: `ESP_ERR_TIMEOUT` (cablaggio, indirizzo, latenza), `slave 0x00/0xFF`
   (byte spuri: terminazione/PE), `CRC errato` (rumore, baud/parita'),
   `eccezione Modbus 0x02` o `formato intero` (contatore da riconfigurare).
8. Minimi di stack di valvola e telemetria nel log (allarme sotto 1024 B).
9. GPIO5/6 a 0 V durante e dopo reset, flash USB e accensione: K1/K2 non
   devono scattare.

### Valvola e protezione
10. Cronometrare apertura e chiusura reali a 24 VAC/50 Hz: il motore deve
    fermarsi sul finecorsa prima che K2 si sganci a 13 s.
11. Perdita simulata (`lk_vol` 0,01 m³, `lk_close=1`): chiusura, OPEN da HA
    rifiutato, ACK, OPEN accettato. Ripetere durante un'apertura in corso.
12. **Togliere i 12 V con allarme attivo**: al riavvio l'allarme deve esserci
    ancora (log "precedente al riavvio", HA `Allarme perdita` ON) e con
    `vlv_boot=1` la valvola non deve aprirsi.
13. RS485 scollegato: `meter/availability` offline in ~35 s, `meter_silent`
    dopo ~6 minuti, nessuna chiusura; ricollegando le letture riprendono.
14. GPIO7/8 all'oscilloscopio con 24 VAC: niente `settling` persistente,
    `open_side` solo a valvola aperta.

### Rete, Home Assistant, OTA
15. Skill `ha-field-test` (sequenza completa), con `mosquitto_sub` aperto.
16. Router spento 2 minuti: ritorno di `connesso, IP` entro ~1 minuto dal
    ritorno del router.
17. Skill `ota-release`: 1.0.0 → 1.1.0 da HA (conferma), 1.2.0 con SSID
    sbagliato (rollback a ~10 minuti), upload di un file non valido dal portale
    seguito da riavvio: **non** deve comparire `pending_verify`.
18. 48 h al banco osservando `diag/heap`, `diag/largest_block`,
    `diag/min_free`, `diag/mqtt_dropped`, `diag/meter_errors`, `uptime`.

## Automazioni Home Assistant per il collaudo

Entity id derivati dal nome di default "WaterControl": controllarli in
Impostazioni → Entita'. Sostituire `notify.notify` con il servizio del telefono.

```yaml
- id: watercontrol_allarme_perdita
  alias: "WaterControl - Allarme perdita"
  mode: single
  triggers:
    - trigger: state
      entity_id: binary_sensor.watercontrol_allarme_perdita
      to: "on"
  actions:
    - action: notify.notify
      data:
        title: "ALLARME PERDITA ACQUA"
        message: >-
          Motivo: {{ states('sensor.watercontrol_motivo_allarme') }} -
          valvola: {{ states('valve.watercontrol_valvola') }}
          ({{ states('sensor.watercontrol_stato_valvola') }}).

- id: watercontrol_valvola_anomala
  alias: "WaterControl - Valvola sconosciuta o guasta"
  mode: single
  triggers:
    - trigger: state
      entity_id: valve.watercontrol_valvola
      to: "unknown"
      for: "00:01:00"
    - trigger: state
      entity_id: sensor.watercontrol_stato_valvola
      to: "fault"
    - trigger: state
      entity_id: binary_sensor.watercontrol_anomalia_feedback_valvola
      to: "on"
      for: "00:00:30"
  actions:
    - action: notify.notify
      data:
        title: "WaterControl - anomalia valvola"
        message: >-
          Valvola {{ states('valve.watercontrol_valvola') }},
          stato {{ states('sensor.watercontrol_stato_valvola') }},
          feedback {{ states('sensor.watercontrol_feedback_valvola') }}.

- id: watercontrol_offline
  alias: "WaterControl - Non disponibile da 10 minuti"
  mode: single
  triggers:
    - trigger: state
      entity_id: valve.watercontrol_valvola
      to: "unavailable"
      for: "00:10:00"
  actions:
    - action: notify.notify
      data:
        title: "WaterControl offline"
        message: "La protezione locale resta attiva, ma HA non riceve allarmi."
```

Per il dispositivo offline si usa la valvola: i sensori del contatore
(`avty_mode: all`) diventano `unavailable` anche solo con il contatore muto.
Nel dashboard Energia → Acqua usare `sensor.watercontrol_consumo_totale`.
