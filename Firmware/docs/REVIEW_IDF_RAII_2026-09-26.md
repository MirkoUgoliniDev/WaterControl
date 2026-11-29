# Revisione ESP-IDF, RAII e concorrenza — 26 settembre 2026

## Correzioni successive alla revisione

Su richiesta dell'utente sono state implementate le correzioni R1–R4 nel
working tree. Le sezioni di audit sotto descrivono il codice precedente.

| Rilievo | Correzione | Verifica mirata |
|---|---|---|
| R1 — perdita IP | Invalida IP e disponibilità; attiva AP anche con STA associata; ignora eventi tardivi dopo recupero/disconnessione | LOST_IP senza DISCONNECTED, AP fallito e retry, GOT_IP e chiusura AP |
| R2 — attesa rete al boot | Contatore e primo tick prima del Wi-Fi; eliminata attesa DHCP; callback installata prima dell'avvio del task | Primo poll e callback eseguiti prima del ritorno della factory, anche con polling di un'ora |
| R3 — disponibilità MQTT nel teardown | Chiusura del trasporto dal task MQTT prima di stop, mantenendo efficace il Last Will; nessuna dipendenza dall'outbox | Coda piena, retry evento, riconnessione durante arresto e inizializzazioni fallite |
| R4 — recupero fault | Pulsante HA e comando `valve/reset_fault` (`PRESS`, senza retain), protetti da interlock | Rifiuto con allarme/manovra/riavvio/shutdown; ritorno Unknown senza movimento; discovery a 27 entità |

Il recupero valvola non riconosce l'allarme perdite e non cancella la diagnostica
dei contatti. Dopo aver risolto il guasto, il comando abilita una successiva
manovra esplicita: non apre e non chiude automaticamente.

Per MQTT viene usato il trasporto SDK ottenuto in BEFORE_CONNECT e chiuso
nel contesto serializzato del task MQTT tramite evento custom. Il successivo
stop non può consegnare DISCONNECT sul socket già chiuso. Il broker produce
offline con il Last Will; non è una conferma sincrona di ricezione del broker.
Una riconnessione durante il teardown viene chiusa prima di pubblicare online.
La coda eventi MQTT ha almeno due posti, verificati in compilazione, e il
distruttore mantiene al massimo un evento applicativo pendente: rimane spazio
per l'evento SDK. L'evento di chiusura usa il trasporto solo nello stato Connected,
evitando handle precedenti mentre l'SDK ricrea il trasporto per riconnettersi.
Il distruttore va chiamato fuori dalle callback MQTT e dopo l'arresto dei
chiamanti esterni (come avviene con TelemetryPublisher nel main).

L'ordine di distruzione resta corretto dopo l'anticipo del contatore: i servizi
di rete vengono rilasciati prima di meter, poi control/valve/AppContext/leak/LED.
Le callback meter non dipendono dai servizi di rete. La factory ora accetta
callback e contesto opzionali per non perdere un campione ricevuto sull'altro
core prima del ritorno da create().

### Verifica delle correzioni

- Suite aggiornata `tests/host/run.cmd --asan`: **15 eseguibili superati**, codice
  0, senza segnalazioni AddressSanitizer; **100.000 input mutati** e **27 entità
  discovery** verificati. Eseguita nuovamente dopo l'ultima modifica MQTT.
- Revisione incrociata delle modifiche: verificati ordine di lifetime, recupero
  IP, recupero valvola e interleaving MQTT INIT/BEFORE_CONNECT/CONNECTED/shutdown.
- Configurazione effettiva generata: `CONFIG_MQTT_EVENT_QUEUE_SIZE=2`, lock API
  MQTT abilitati. SDK e componenti managed non modificati.
- Build ESP-IDF 6.1 per ESP32-S3: **riuscita**, codice 0, con rigenerazione
  della configurazione e ricompilazione dei componenti interessati (892 step).
  `build/WaterControl.bin`: **0x10f2a0 byte (1.110.688)**, **74% libero** nello
  slot OTA da 4 MiB; controllo dimensioni bootloader superato.
  Eseguita tramite `cmake --build build` con la toolchain della cache e
  `ESP_ROM_ELF_DIR` impostato alla directory ROM installata. Restano gli avvisi
  SDK/Kconfig preesistenti; nessun errore di compilazione o del generatore GDB.
- `git diff --check`: superato. Nessun commit o modifica del managed SDK.
- Log host: `build/fixes-2026-09-26-asan.log`; log build:
  `build/fixes-2026-09-26-build.log`.

Restano necessarie le prove sulla scheda e sul broker reale elencate in
[testing.md](testing.md). Nessun flash eseguito; gli allarmi non persistiti,
la politica di apertura al boot e i limiti di sicurezza di rete già documentati
non cambiano con queste quattro correzioni.

## Audit iniziale (prima delle correzioni)

Revisione del commit `75e7335`, con working tree inizialmente pulito. Tre
agenti hanno esaminato separatamente wrapper/Wi-Fi, controllo locale e
rete/OTA/configurazione; il coordinatore ha ricontrollato i rilievi e avviato
le verifiche. Non sono state applicate correzioni al firmware.

## Esito

L'impostazione RAII è solida: ownership esplicita, factory con `unique_ptr`,
rilascio delle inizializzazioni parziali, arresto cooperativo e join dei task,
sincronizzazione delle callback e ordine di distruzione ragionato. Nei percorsi
esaminati non sono emersi nuovi use-after-free o violazioni concrete di ownership.
Questo non dimostra l'assenza di tutte le race su ESP32-S3.

Non è corretto dichiarare il progetto interamente privo di problemi: restano
tre difetti funzionali e una lacuna di recupero descritti sotto. P2 indica un
problema da correggere o risolvere esplicitamente nei requisiti applicativi.
RAII è un criterio di gestione delle risorse, non una certificazione ESP-IDF.

## R1 — P2: stato Wi-Fi obsoleto dopo perdita IP senza disassociazione

Riferimenti: `components/wifi_manager/wifi_manager.cpp:459` e `:287`.

`handle_ip_event()` scarta ogni evento diverso da `IP_EVENT_STA_GOT_IP`.
Se il lease DHCP scade mentre la radio resta associata, il gestore mantiene
`Connected`, il vecchio indirizzo e il bit di connessione. Il timer di retry
ritorna immediatamente vedendo Connected: non attiva il recupero applicativo
o l'AP di configurazione. Il client DHCP del sistema può comunque recuperare
autonomamente; il difetto non implica che ogni perdita IP sia definitiva.

Il percorso è stato confrontato con `lwip/src/core/ipv4/dhcp.c` e
`esp_netif/lwip/esp_netif_lwip.c` nell'SDK locale. La configurazione abilita
il timer LOST_IP a 120 s. La [documentazione Espressif sugli eventi IP](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s2/api-guides/wifi-driver/overview.html#ip-event-sta-lost-ip)
conferma il significato dell'evento; sebbene lo descriva generalmente come
ignorabile, qui lo stato applicativo controlla anche il recupero e risulta errato.

Intervento: gestire LOST_IP, invalidare indirizzo/bit e predisporre recupero
anche con associazione ancora attiva. Verifica necessaria: GOT_IP → LOST_IP
senza DISCONNECTED, quindi recupero e nuova acquisizione IP.

Riproduzione host aggiuntiva eseguita con MSVC e AddressSanitizer:
`build/audit-2026-09-26/wifi_lost_ip_repro.cpp` e relativo runner `.cmd`.
Dopo l'iniezione di LOST_IP sul gestore di produzione: stato Connected,
IP precedente conservato, `wait_connected=1`, zero tentativi di connessione
al tick successivo e AP inattivo. Il test dimostra il difetto e termina con
codice 0; non è una regressione che attesta comportamento corretto. L'emissione
dell'evento da parte del DHCP reale è verificata sul sorgente SDK, non simulata
dal test. Firmware e test tracciati restano invariati.

## R2 — P2: avvio della protezione locale subordinato al Wi-Fi

Riferimenti: `main/main.cpp:634`, `:678`, `:741`.

Il main attende fino a 30 s la connessione prima di creare PandaMeter; anche
`control.tick()` inizia successivamente. Dopo un reset con valvola già aperta
e rete indisponibile, l'attesa aggiunge fino a 30 s senza acquisizione di portata
e volume. La valvola viene inizializzata prima della rete, ma il contatore no.

Intervento: avviare acquisizione e sorveglianza prima dell'attesa della rete,
rendendo non bloccante la sequenza di connessione. Verificare sul dispositivo
il primo campione e l'intervento locale durante il boot con AP assente.
Il ritardo è confermato dall'ordine delle chiamate; non è stato misurato al banco.

## R3 — P2: messaggio MQTT offline non garantito nel distruttore

Riferimenti: `components/ha_mqtt/ha_mqtt.cpp:181`, `:323`;
`managed_components/espressif__mqtt/mqtt_client.c:2319`.

Il distruttore accoda availability=offline e arresta subito il client.
Nella versione MQTT installata, stop invia DISCONNECT e ferma il worker senza
drenare l'outbox. Se offline non è ancora stato trasmesso, o è stato rifiutato
per coda piena, il broker può conservare il retained online. Il DISCONNECT
ordinato impedisce l'invio del Last Will, lasciando una disponibilità falsa.

Intervento: assicurare il completamento della notifica prima dell'arresto,
con gestione esplicita di timeout/fallimento. Conferma mediante lettura del
componente reale; non è stata eseguita una prova con broker. Nel main attuale
il normale ciclo è infinito: questo riguarda il contratto di teardown del
componente, non il percorso di `esp_restart()`.

## R4 — P2: manca un recupero applicativo esplicito dal fault valvola

Riferimenti: `components/valve_3point/valve_3point.cpp:478`, `:526`, `:619`;
`main/control_interlock.hpp:33`.

Una chiusura ordinaria con feedback bloccato sul lato aperto entra in Fault.
I comandi ordinari successivi vengono rifiutati anche dopo il ripristino del
sensore. Esiste `reset_fault()`, ma l'applicazione non lo chiama né espone un
comando equivalente. La chiusura forzata da allarme rimane disponibile.

Il fault memorizzato è una scelta difensiva corretta; la lacuna è il recupero
operativo, che richiede attualmente un riavvio o un successivo allarme forzato.
Definire un comando esplicito di recupero con interlock e verifica, oppure
documentare il riavvio come procedura deliberata. Non azzerare automaticamente
il fault. Il test feedback esistente copre l'ingresso in Fault e la chiusura
forzata, ma non fornisce un percorso di recupero dall'interfaccia applicativa.

## Verifiche

- `tests/host/run.cmd --asan`: codice 0; 14 eseguibili superati, senza errori
  AddressSanitizer segnalati, 100.000 input mutati dei parser e 26 payload discovery.
- Confronto delle API critiche con SDK locale `C:/esp/v6.1/esp-idf`, versione 6.1,
  e dipendenze bloccate MQTT 1.1.0 / led_strip 3.0.3.
- Verificati in particolare join, stop timer bloccante, unregister callback,
  teardown delle netif, cleanup OTA e transazioni NVS.
- Build incrementale `cmake --build build`: codice 0, rigenerazione CMake
  completata e verifica degli artefatti applicazione/bootloader superata.
  Immagine applicativa `0x10ed40` byte, 74% libero nello slot OTA da 4 MiB.
  Nessuna ricompilazione dei sorgenti applicativi era necessaria: non sono stati
  modificati. Non si tratta di una build pulita da zero.
- L'attivazione standard `export.ps1` fallisce per percorsi Python/constraints
  incoerenti nell'ambiente. La build è stata eseguita con i tool già indicati
  dalla cache CMake, impostando PATH e IDF_PATH solo nel processo. Restano
  avvisi SDK sugli include privati Wi-Fi/wpa_supplicant, differenze tra default
  Kconfig e sdkconfig e un errore del generatore dei simboli ROM per GDB;
  quest'ultimo non ha impedito il completamento della build firmware.
- `git diff --check`: superato; unico nuovo file tracciabile, questo rapporto.

Gli stub host non riproducono lo scheduling SMP, la radio, il broker o il circuito.
AddressSanitizer non è ThreadSanitizer. Nessun flash o collaudo hardware eseguito.

## Limiti già noti

Allarmi in RAM cancellati dal reset e apertura opzionale al boot; HTTP Basic
e password bootstrap derivata dal MAC; MQTT senza TLS; OTA HTTP consentito e
firma firmware non imposta. Sono comportamenti già documentati, non nuove
violazioni RAII. Rimangono da validare tempi reali, memoria/stack sotto carico,
relè durante reset/brownout e politica di riapertura dopo un allarme.
