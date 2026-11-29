# Revisione avversariale dopo le correzioni — 25 settembre 2026

## Aggiornamento: A1–A3 corretti

Le tre correzioni sono implementate nel working tree, preservando i lavori
precedenti. Le sezioni di revisione sotto descrivono il comportamento prima
di queste modifiche.

| Problema | Implementazione | Regressioni |
|---|---|---|
| A1 | `main/control_config.hpp` ricava il timeout dalla stessa `MeterConfig` sanitizzata usata dal contatore | polling 10/300/600/3600 s, retry predefiniti/massimi, soglie volume/durata, chiusura richiesta e reale silenzio |
| A2 | `connect_sta()` e `record_sta_failure()` contabilizzano fallimenti sincroni e asincroni; busy non consuma tentativi | errori dall'avvio senza DISCONNECTED, budget misto, busy, fallback e ritorno IP |
| A3 | `main/app_command_queue.hpp`: 16 ausiliari FIFO e uno spazio dedicato all'ultima destinazione valvola, allocati su heap | raffiche OTA, overflow, migliaia di destinazioni opposte, wrap/interleaving, payload URL, pending e interlock ACK/OPEN |

Per A1 rimane una grazia minima di 300 s. Il budget include pausa di polling,
transazioni con eco e retry, più 5 s di margine. Il confronto con il driver
ESP-IDF 6.1 ha verificato che `uart_read_bytes()` riusa il timeout per ciascun
frammento ricevuto: il calcolo considera anche questo caso, non una deadline
globale per chiamata. Con i parametri UART predefiniti: polling 300 s → timeout
474 s; polling 600 s → 774 s; polling 3600 s → 3774 s. Il massimo derivato con
tutti i parametri al limite è 5706 s. Un polling lento mantiene la sua latenza
di rilevamento, ma non azzera più l'episodio per un falso silenzio.

Per A2 `max_retries` continua a escludere il primo tentativo: con valore 3,
il fallback avviene dopo quattro fallimenti complessivi. Non ci sono retry
ricorsivi o cicli immediati; il timer mantiene il recupero periodico. Un
tentativo accettato viene contato quando fallisce asincronamente, mentre una
richiesta rifiutata viene contata subito; `ESP_ERR_WIFI_STATE` è escluso.

Per A3 la sostituzione interessa solo una precedente destinazione valvola.
Il nuovo target assume la propria posizione rispetto agli ausiliari, mantenendo
l'ordine di acknowledge e apertura. Una FIFO ausiliaria piena rifiuta il nuovo
ausiliario senza espellere lavoro accettato. Il main drena al massimo 17 comandi
per ciclo; entrambe le barriere di riavvio considerano tutto il lavoro pendente.
L'interlock e la precedenza delle chiusure forzate rimangono attivi.

### Esiti finali

- `tests/host/run.cmd`: **14 test e 26 discovery passati**, codice 0.
- `tests/host/run.cmd --asan`: **intera suite passata**, senza segnalazioni AddressSanitizer, codice 0.
- `idf.py build`: **riuscita**, con ricompilazione dei sorgenti modificati; aggiornato `build/WaterControl.bin`, **1.109.312 byte**, 74% libero nello slot OTA da 4 MiB.
- `git diff --check`: superato. Modifiche preesistenti preservate.

Log: `build/adversarial-fixes-host.log`, `build/adversarial-fixes-asan.log`,
`build/adversarial-fixes-build.log`. I test mirati degli agenti sono sotto
`build/fix-a1`, `build/fix-a2` e `build/adversarial/queue_fix`.
Non sono stati effettuati flash o collaudi sulla scheda: restano necessari
per validare temporizzazioni reali, radio, relè e contatore.

## Esito

Tre ulteriori difetti riprodotti nel working tree successivo alle correzioni
R1–R5. Le prove sono state condotte da tre agenti su controllo acqua,
HTTP/OTA/MQTT e lifecycle, con verifica e prove di integrazione del coordinatore.
Durante la fase di sola revisione non erano stati modificati firmware o test;
A1–A3 erano ancora aperti. Le correzioni successive sono descritte
nell'aggiornamento iniziale. Le riproduzioni del comportamento precedente
restano sotto `build/adversarial`.

La priorità P2 indica un difetto concreto da correggere; per A1 l'impatto sulla
protezione è elevato ma richiede una configurazione non predefinita, non
impostabile dal form attuale. Non sono stati ripresentati come nuove scoperte
i limiti già documentati su TLS, credenziali bootstrap, allarmi non persistiti
e assenza di collaudo elettrico.

## A1 — P2: polling consentito incompatibile con il timeout di silenzio

Riferimenti: `components/config_store/config_store.cpp:220`,
`components/leak_guard/leak_guard.hpp:53`,
`components/leak_guard/leak_guard.cpp:129`, `main/main.cpp:585` e `:687`.

La configurazione accetta `meter_poll_ms` fino a 3.600.000 ms. Il main lo passa
al contatore, ma lascia la soglia `meter_silence_s` al default di 300 secondi.
Con un polling di 600 secondi, il sistema dichiara silenzioso un contatore
che sta rispondendo regolarmente secondo la configurazione. Ogni intervallo
interrompe l'episodio di consumo e impedisce l'accumulo delle soglie.

Prova eseguita:

- `WaterControlSettings::sanitize()` mantiene `meter_poll_ms=600000`;
- letture valide ogni 600 s, portata continua di 1 m³/h, durata totale 2 ore;
- soglie predefinite di 60 minuti e 0,5 m³, chiusura automatica abilitata;
- risultato: 2 m³ consumati, **zero richieste di chiusura**, allarme
  `MeterSilent` ancora memorizzato ed episodio azzerato.

Il valore è raggiungibile tramite NVS/API di configurazione, non dal portale
attuale; il polling predefinito di 10 secondi non presenta questa incompatibilità.
Il reset dopo un vero intervallo senza dati è intenzionale: il difetto è
l'assenza di un vincolo comune fra parametri accettati e timeout usato dal main.

Correzione proposta: rendere coerenti polling e timeout, includendo il tempo
della transazione e dei retry, oppure rifiutare i polling incompatibili con
la sorveglianza. Aggiungere un test d'integrazione sulla costruzione delle
configurazioni applicative, oltre ai test separati dei componenti.

Riproduzione: `build/adversarial/integration/run.cmd`, dalla radice del progetto;
sorgenti `poll_config.cpp` e `poll_leak.cpp`. Due eseguibili usano rispettivamente
ConfigStore e LeakGuard di produzione con gli stub esistenti. Codice di uscita 0.

## A2 — P2: errori Wi-Fi sincroni non portano al fallback AP

Riferimenti: `components/wifi_manager/wifi_manager.cpp:300`, `:393`,
`:403-410`.

Il budget dei tentativi cresce esclusivamente nel callback
`WIFI_EVENT_STA_DISCONNECTED`. Se `esp_wifi_connect()` rifiuta immediatamente
la richiesta e non segue tale evento, il timer continua a chiamarla ma non
incrementa il contatore e non attiva l'AP.

Fault injection dall'avvio, con `max_retries=3`: **11 chiamate fallite,
`retries=0`, AP assente, stato `connecting`**. Il caso non è coperto dal test
precedente, che iniettava l'errore di connessione soltanto dopo l'attivazione
del fallback. L'header SDK locale `esp_wifi.h` documenta errori sincroni della
chiamata; il test non presume una disconnessione per una richiesta rifiutata.

Correzione proposta: gestire e contabilizzare i fallimenti sincroni effettivi,
distinguendoli dalle risposte che indicano un'operazione già in corso. Dopo la
soglia deve essere disponibile il recupero AP, mantenendo i retry periodici.

Riproduzione con WifiManager di produzione:
`build/adversarial/lifecycle/run.cmd`, sorgente `connect_failure.cpp`, codice 0.
Prova rieseguita anche dal coordinatore. Non simula il driver radio reale.

## A3 — P2: una raffica OTA può eliminare la chiusura manuale in coda

Riferimenti: `main/main.cpp:453-472`, ciclo di drenaggio `:739` e pausa `:859`.

La coda da 16 elementi contiene insieme comandi valvola, protezione e OTA.
Quando è piena, il nuovo comando elimina quello più vecchio indipendentemente
dalla categoria. La motivazione nel codice assume invece che i comandi nuovi
sostituiscano la destinazione dell'attuatore.

Prova: inviare `ValveClose`, poi 16 `OtaCheck` prima del drenaggio. Risultato:
**nessun `ValveClose` e 16 `OtaCheck` rimangono nella coda**. Non è arrivato
alcun nuovo comando valvola che annulli la chiusura. Una raffica entro la pausa
ordinaria di 250 ms del main è sufficiente a costruire questo scenario.

Lo scarto produce un log seriale, ma nessuna risposta applicativa MQTT al
mittente. Il difetto riguarda la chiusura manuale: le chiusure automatiche
da allarme passano direttamente alla valvola e non sono eliminate da questa coda.

Correzione proposta: separare o riservare capacità ai comandi di controllo,
oppure accorpare per categoria mantenendo l'ultima destinazione valvola.
Comandi OTA ripetuti non devono sostituire una richiesta di attuazione.

Riproduzione: `build/adversarial/integration/queue.cmd`, codice 0. Il corpo di
`on_ha_command()` è stato estratto testualmente dal main in `queue_function.inc`;
la prova usa gli enum reali e una coda host FIFO limitata a 16 elementi.
È una prova deterministica della policy della callback, non l'esecuzione
integrale di `app_main` su FreeRTOS.

## Controprove superate

- **2.048 sequenze di 10 comandi valvola**, partendo da Open e Closed: dopo
  il drenaggio del worker, destinazione finale sempre uguale all'ultimo comando
  e relè disalimentati. Codice produzione, artefatti in
  `build/adversarial/control/sequence.cpp` e `run.cmd`.
- **149 casi HTTP aggiuntivi con AddressSanitizer**: 138 alterazioni del token
  o dell'origine, 10 input ostili e un salvataggio legittimo IPv6/origine
  normalizzata. Nessuna scrittura NVS o avvio OTA per le richieste rifiutate.
  Artefatti in `build/adversarial/http/hostile.cpp` e `run.cmd`.
- Nessun ulteriore bypass CSRF o difetto confermato nei percorsi esaminati di
  prenotazione OTA, protezione della partizione pronta, teardown, join RAII e
  precedenza delle chiusure forzate.

Nella fase di sola revisione non era stata ripetuta la build generale.
Le prove avversariali cercavano controesempi oltre alla suite già passata. Gli stub
non dimostrano il comportamento elettrico, il scheduling dual core, la
persistenza dopo blackout o il percorso completo browser–HTTP–flash sulla scheda.
