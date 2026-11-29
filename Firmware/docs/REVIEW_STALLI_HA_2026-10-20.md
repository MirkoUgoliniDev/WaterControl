# Revisione avversariale su stalli e integrazione Home Assistant — 20 ottobre 2026

Due revisioni indipendenti, condotte sul branch `FIX`: una su deadlock, livelock
e stalli funzionali dell'intero firmware, una sulla comunicazione MQTT con Home
Assistant. Le precedenti revisioni in `docs/` sono state trattate come non
attendibili e riverificate nel codice: tutte le correzioni del 10 settembre
risultano presenti.

## Esito

Nessun deadlock o livelock in regime stazionario nel codice applicativo.
L'ordine dei lock e' coerente (`OtaUpdater::mutex_` → `command_gate` →
`write_mutex_` solo try-lock → `ControlInterlock::gate_` → `LeakGuard`/`Valve`
→ `StatusLed`; `MQTT_API_LOCK` → `command_gate` mai l'inverso), nessun mutex
applicativo e' tenuto attraverso I/O di rete o UART, i produttori verso il task
main sono tutti non bloccanti, la coda comandi e' drenata a lotti limitati.

I problemi trovati sono stalli funzionali, rischi di dimensionamento e
semantica Home Assistant. Tutti corretti nel working tree di questa revisione.

## Correzioni

| # | Gravita' | Problema | Correzione |
|---|---|---|---|
| 1 | Alta | Ogni messaggio MQTT QoS 0 costava 1 s (`CONFIG_MQTT_POLL_READ_TIMEOUT_MS=1000`, un invio per giro del task client): la raffica di telemetria impiegava oltre 10 s, lo stato valvola dopo un comando finiva in coda dietro e la scadenza di 30 s dell'outbox scartava in silenzio anche i QoS 1 retained | `sdkconfig.defaults`: poll a 50 ms. Telemetria: stato valvola pubblicato per primo |
| 2 | Media | Valvola a meta' corsa in `Fault` con micro ausiliario incollato: la chiusura ordinaria si interrompeva a meta' travel, il reset riportava a Unknown e il CLOSE successivo ripeteva identico; solo la chiusura forzata dell'allarme completava la corsa | `valve_3point.cpp` `evaluate()`: in chiusura il feedback non interrompe mai la corsa; avviso una volta, esito Unknown se i contatti non concordano, `Fault` solo da timeout |
| 3 | Media | Conferma OTA solo con broker MQTT connesso e contatore letto entro 120 s: broker in riavvio, contatore scollegato o DHCP lento producevano rollback a ogni installazione; la conferma manuale passava anch'essa da MQTT | `main.cpp`: criterio a due livelli (pieno a 5 s; ridotto = raggiungibile + valvola non Fault a 120 s; rollback a 600 s). Portale: `POST /confirm` e pulsante visibile solo con immagine in attesa |
| 4 | Media | Download OTA senza scadenza complessiva: un server che gocciola byte entro il timeout di read teneva `session_busy_` per sempre (upload web, manifest e riavvio da `/save` rifiutati) | `OtaConfig::download_deadline_ms` (15 min) verificato a ogni `esp_https_ota_perform` |
| 5 | Media | Stack del task `sys_evt` a 2304 B con creazione netif, avvio AP e log negli handler di `wifi_manager`; con stack check STRONG un overflow e' panic e, in verifica OTA, rollback | `CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE=4096` |
| 6 | Media | A ogni riconnessione `meter/availability=offline` precedeva discovery e telemetria: i 12 sensori del contatore passavano `unavailable` per secondi in HA | Rimosso l'offline a priori (il LWT copre il dispositivo sparito); disponibilita' pubblicata prima dei valori |
| 7 | Bassa | Comando `leak/enable` perso se coincideva con un `/save` (try-lock fallito, nessun retry): HA mostrava lo stato richiesto, il guard restava com'era | Il guard e' applicato subito; la persistenza NVS, se rinviata, si ritenta dal ciclo principale |
| 8 | Bassa | Comandi MQTT scartati nella finestra di prenotazione riavvio anche quando il riavvio poi non avveniva | Accodati: `commit_reboot` rifiuta con comandi pendenti, il guard cade, il comando viene eseguito, il riavvio richiesto di nuovo |
| 9 | Bassa | TWDT sorvegliava solo il task main: un blocco del task valvola avrebbe reso inefficace la chiusura di emergenza senza reset | Task valvola iscritto al TWDT, reset nel ciclo e in ogni attesa a fette; cancellazione prima del parcheggio |
| 10 | Bassa | Stack valvola (3072) e telemetria (4096) non misurati al picco | 4096 e 6144; minimo di stack libero loggato dopo la prima manovra e la prima discovery |
| 11 | Bassa | `push_write` teneva il mutex OTA durante `esp_ota_write` (cancellazione settore): il ciclo di sicurezza attendeva su `snapshot()` a ogni chunk | Scrittura fuori lock con `push_writing_` e rivalidazione della generazione di sessione |
| 12 | Bassa | Valvola esposta come `switch`: `opening`/`closing` ignorati, toggle che "torna indietro" durante la corsa | Entita' MQTT `valve` (open/opening/closed/closing, `dev_cla` water), stesso `uniq_id`; config `switch` legacy cancellata con payload vuoto retained |
| 13 | Bassa | `leak/volume` con `state_class: total_increasing`: ogni azzeramento dell'episodio letto da HA come reset del contatore e sommato ai consumi | `measurement` |
| 14 | Bassa | Password MQTT senza utente ignorata in silenzio; `MQTT_EVENT_ERROR` senza dettagli | Avviso alla creazione del client; log del `connect_return_code` |
| 15 | Bassa | `homeassistant/status` non sottoscritto: con broker senza persistenza riavviato, le entita' ricomparivano solo al reconnect del dispositivo | Sottoscritto; su `online` discovery e snapshot ripetuti |
| 16 | Igiene | `~HaMqtt` poteva ciclare per sempre con `transport_` nullo e client connesso (percorso mai eseguito in produzione) | Ciclo limitato a 50 tentativi, poi `esp_mqtt_client_stop` |

## Seconda passata

Una revisione indipendente delle correzioni ha trovato e fatto correggere:

- Il criterio OTA ridotto contava come "raggiungibile" anche l'AP aperto dal
  `wifi_manager` come ripiego dopo cinque connessioni STA fallite: un firmware
  con il Wi-Fi rotto sarebbe stato confermato. Ora l'AP conta solo senza SSID
  configurato.
- Con il solo ingresso primario cablato, la chiusura con micro incollato
  sarebbe terminata in `Closed`: `completed_state()` ora confronta il feedback
  anche con un ingresso solo.
- Con i comandi accodati durante la prenotazione, un flusso continuo poteva
  rinviare un rollback a oltranza (il worker OTA non applica timeout del guard
  al rollback): con rollback in corso i comandi pendenti non pongono il veto.
- Un `homeassistant/status online` retained raddoppiava la discovery a ogni
  connessione: si accetta solo non retained.
- Abbreviazione discovery dello stato chiuso corretta in `stat_clsd`
  (verificata sul sorgente di Home Assistant); con `stat_closed` HA avrebbe
  rifiutato la config della valvola.

## Verifiche

- `tests/host/run.cmd`: suite completa superata, codice 0.
- `tests/host/run.cmd --asan`: superata, nessuna segnalazione AddressSanitizer.
- `idf.py build` con ESP-IDF 6.1 (`C:\esp\v6.1\esp-idf`): riuscita, 73 % di
  spazio libero nello slot applicativo da 4 MiB.
- Test aggiornati: chiusura con feedback incollato completa la corsa con esito
  Unknown (`valve_feedback_test`); discovery `valve` e rimozione dello switch
  legacy, `leak_volume` measurement, birth di HA (`mqtt_test`,
  `check_discovery.py`, `mqtt_identity_test`); `POST /confirm` nascosto senza
  immagine in attesa, efficace con una (`provisioning_handler_test`).

## Limiti

- La latenza MQTT e la saturazione dell'outbox sono state dedotte dal sorgente
  di esp-mqtt (`managed_components/espressif__mqtt`), non misurate sulla
  scheda: osservare `diag/mqtt_dropped` e la latenza di `valve/state` dopo un
  comando.
- I minimi di stack vanno letti dai log al primo avvio e usati per
  ridimensionare i task; i valori scelti sono conservativi, non misurati.
- Il criterio ridotto di conferma OTA accetta un firmware con broker o
  contatore assenti: e' una scelta deliberata per non rendere impossibile
  l'aggiornamento di riserva dal browser. Il rollback resta per valvola in
  Fault o dispositivo irraggiungibile per 10 minuti.
