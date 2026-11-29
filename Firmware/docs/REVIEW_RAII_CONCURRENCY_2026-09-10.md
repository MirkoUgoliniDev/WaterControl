# Revisione RAII, concorrenza e robustezza — 10 settembre 2026

## Ambito e metodo

Revisione del codice applicativo `main/` e di tutti i componenti proprietari,
partendo dal commit `1c1f6af`. Tre agenti hanno esaminato gruppi distinti di
componenti; il coordinatore ha verificato l'integrazione. Un secondo passaggio
incrociato ha cercato difetti anche nelle correzioni, soprattutto nei percorsi
allarme, riavvio, salvataggio e distruzione.

Sono stati controllati ownership, errori di inizializzazione, durata dei
callback, ordine dei mutex, passaggio dei comandi, limiti dei parser e
temporizzazioni. Le assunzioni sul framework sono state confrontate con i
sorgenti locali ESP-IDF 6.1: FreeRTOS, esp_timer, esp_event, esp_netif,
esp_http_server, esp_https_ota e MQTT. Non è un audit integrale del codice di
terze parti e non costituisce una prova di assenza di ogni possibile difetto.

## Difetti confermati e correzioni

| Area | Difetto e conseguenza | Correzione e riscontro |
|---|---|---|
| Terminazione task | Il join poteva scadere dopo 200 ms anche senza timeout richiesto; alcuni distruttori proseguivano liberando il contesto del task. A 100 Hz il ritardo di 2 ms diventava zero. | Join effettivamente bloccante per i distruttori, minimo un tick, conservazione del segnale dopo timeout finito. Test sul codice RAII reale con scheduler simulato. |
| Telemetria | Il distruttore tornava dopo 5 s lasciando il worker vivo e referenze a `this` e MQTT. | Il timeout produce una diagnosi; la distruzione attende comunque il join prima di liberare la mailbox. |
| Memoria e risorse | Mutex non allocati diventavano operazioni senza sincronizzazione; semafori nulli simulavano un join riuscito; alcune factory non gestivano l'allocazione fallita. | Controlli `valid()`, factory `nothrow`, nessuna sincronizzazione silenziosamente disabilitata. Rollback UART, divieto di riconfigurare risorse già possedute, chiusura NVS senza commit implicito, coda applicativa rilasciata dal proprietario. |
| Timer e Wi-Fi | Fermare/eliminare il timer non attendeva necessariamente il callback; la riconnessione poteva bloccare il task comune dei timer. Alcuni helper netif provocavano panic su OOM. | Callback timer limitato all'accodamento sul loop eventi; arresto bloccante e deregistrazione prima del rilascio. Creazione netif con errori verificabili e singolo proprietario del driver. |
| Allarme memorizzato | Letture durante la disabilitazione, disabilitazioni ripetute e cambi di configurazione potevano cancellare il motivo dell'allarme. | Solo `acknowledge()` cancella l'allarme. Riabilitare ripristina `Alarm`; disabilitare non autorizza apertura o reset. Regressioni dedicate. |
| Apertura e perdita | Un allarme poteva inserirsi tra il controllo `alarm_latched()` e `open()`. Un acknowledge poteva sorpassare la callback di chiusura. | `ControlInterlock` serializza update, tick e comandi. Test con due thread e callback deliberatamente sospesa. |
| Riavvio e perdita | Una guard positiva lasciava una finestra prima di `esp_restart()`: una nuova perdita incontrava una valvola già riservata al reset. | L'allarme revoca la prenotazione prima della chiusura. `RebootCommit` ricontrolla e mantiene la barriera fino al reset. Test di consenso revocato, retry e azione di reset protetta. |
| Avvio e teardown servizi | HTTP può accettare richieste prima che `create()` ritorni; il callback OTA poteva vedere un riferimento HTTP non ancora pubblicato o già distrutto. | `services_ready`, pubblicazione sotto mutex e `AppShutdownGuard` prima della distruzione dei servizi. Seconda verifica dell'ordine dei lock e delle durate. |
| Tempi della protezione | Tick iniziale zero, timestamp regressivi, flusso zero con soglia zero e acknowledge tardivo del contatore silenzioso davano risultati errati. | Primo tick esplicito, rifiuto delle letture vecchie, flusso positivo e nuova finestra dal momento dell'acknowledge. Test ai confini temporali. |
| Modbus | La rimozione cieca dell'eco poteva eliminare byte di una risposta già arrivata. `retries=255` poteva produrre un ciclo infinito. | Riconoscimento dell'eco per contenuto e CRC, polling serializzato, retry/timeout limitati, uscita invalidata sugli errori. Test con e senza eco e configurazioni estreme. |
| Valvola | `wait_idle()` poteva restituire successo con nuovo lavoro pendente; un comando accodato prima di un fault o dello shutdown poteva ancora partire. | Ricontrollo del predicato sotto mutex e verifica dello stato al dispatch. Interleaving deterministici nei test. |
| Parametri dei task | Stack, priorità o core non validi arrivavano alle API FreeRTOS, provocando assert. | Validazione prima della creazione dei task di valvola, contatore e LED. |
| Priorità e watchdog | `CONFIG_ESP_MAIN_TASK_PRIORITY` non esiste in ESP-IDF 6.1; il main restava a priorità 1. Il task watchdog non aveva il panic abilitato. | `vTaskPrioritySet(nullptr, 6)` esplicito, watchdog con panic e protezione stack strong nei defaults e nella configurazione compilata. |
| Sessione OTA | Il download da URL poteva sovrascrivere un'immagine pronta per il prossimo avvio; il riavvio confermava implicitamente `PENDING_VERIFY`. | Divieto di sovrascrivere lo stato `ReadyToReboot`; conferma solo tramite criterio applicativo o comando esplicito. Il precedente test OTA fallito è stato corretto insieme alla protezione realmente mancante. |
| Lifecycle OTA | Callback cancel sotto mutex, notifiche con handle task in distruzione, sessione push verificata e conclusa in sezioni separate. | Callback cancel fuori mutex, distacco/notifiche sincronizzati, conclusione push indivisibile, client HTTP e sessioni HTTPS posseduti da oggetti RAII. |
| Rete e diagnostica | Manifest in letture parziali, riconnessione durante discovery e callback OTA fuori ordine potevano lasciare dati o retry incoerenti. | Lettura completa e limitata, generazioni di connessione, `OtaSnapshot` e un solo writer applicativo dello stato OTA del LED. |
| Segnalazione allarme | Dopo la disabilitazione, l'allarme ancora memorizzato spariva dal LED e dal sensore MQTT. | LED e `leak/alarm` considerano anche il motivo conservato. Test MQTT prima e dopo acknowledge. |
| Configurazione | Save HTTP e cambio MQTT di abilitazione potevano sovrascriversi. Il marker di salvataggio incompleto veniva letto ma i valori misti erano comunque applicati. | Transazione serializzata, errore di occupato senza attesa dal comando MQTT, barriera rispetto al reset e recupero con default se `cfg_ok` non è confermato. Test con guasti NVS iniettati. |
| Portale | Conversioni numeriche senza limiti, stringhe non codificate, autenticazione documentata ma assente e upload lento senza cancellazione. | Parser limitati, codifica HTML/JSON, autenticazione delle route, cancellazione cooperativa e scadenze complessive di ricezione. Vedi [portale](provisioning.md). |

## Regole di ownership risultanti

Il proprietario di un task rimane vivo fino alla sua effettiva terminazione.
Non si usa la cancellazione forzata di un worker impegnato in una periferica o
nel kernel come scorciatoia per liberare memoria. Le callback non possono
distruggere il proprio componente né rientrare nei metodi indicati come non
rientranti. Il self-join viene diagnosticato esplicitamente.

Le strutture FreeRTOS dei mutex restano allocate dal framework nella memoria
appropriata: non sono state incorporate in oggetti che potrebbero finire in
PSRAM. Un fallimento di allocazione viene gestito dalla factory; violare il
contratto usando un mutex invalido provoca un arresto esplicito, anziché una
race silenziosa.

L'ordine del reset applicativo è `mutex OTA → command_gate → try-lock NVS →
ControlInterlock → mutex LeakGuard/valvola`. Il salvataggio rilascia il mutex
NVS prima di richiedere il riavvio. Nessuna callback guard/cancel viene
eseguita sotto il mutex OTA; la callback finale commit ha invece il contratto
esplicito di non chiamare metodi dell'updater.

## Verifica eseguita

- Suite host di **11 eseguibili**, compilata ed eseguita anche con
  **AddressSanitizer** tramite `tests\host\run.cmd --asan`.
- Test applicativi con due thread per perdita/apertura, perdita/acknowledge
  e mantenimento della barriera durante il reset simulato.
- **100.000 input mutati** per il parser manifest e controllo dei limiti
  dell'header multipart, con allocazioni della dimensione esatta per rilevare
  letture oltre il buffer.
- Regressioni sui sorgenti reali RAII e ConfigStore tramite API di sistema
  simulate, compresi allocazione fallita, timeout e ordine dei guasti NVS.
- Validazione JSON di **26 entità discovery Home Assistant**.
- Compilazione firmware ESP-IDF 6.1 per ESP32-S3, inclusi bootloader e verifica
  dello spazio nei due slot OTA da 4 MiB.

Gli stub non riproducono lo scheduling SMP, il funzionamento elettrico o tutte
le condizioni dello stack di rete. AddressSanitizer verifica errori di memoria
nel codice host eseguito; non è ThreadSanitizer e non dimostra l'assenza di race
su ESP32. I controlli hardware ancora necessari sono in [testing.md](testing.md).

## Effetti operativi e limiti

Il firmware non è stato flashato durante questa revisione. Il portale ora
richiede `admin` e la password descritta in [provisioning.md](provisioning.md).
Una configurazione NVS incompleta viene scartata e richiede riconfigurazione
tramite AP; i default non aprono automaticamente la valvola e non abilitano
la chiusura automatica per perdita. Non si devono interpretare questi default
come una chiusura meccanica garantita.

Un watchdog, brownout o interruzione di alimentazione può ancora resettare il
dispositivo senza eseguire distruttori o guard OTA. L'allarme non è persistito
attraverso questi eventi e una configurazione completa con apertura al boot
mantiene tale comportamento. Il collaudo deve quindi includere reset e
alimentazione, insieme a una verifica della politica di apertura scelta.

Restano fuori da questa revisione la certificazione della sicurezza idraulica,
il funzionamento dei relè durante reset/brownout e l'autenticità crittografica
degli aggiornamenti. Basic HTTP e la password bootstrap derivata dal MAC non
rendono il portale adatto a reti non fidate. GPIO7/GPIO8 restano i due lati del
micro di apertura Caleffi: nessuno dei due certifica da solo la chiusura totale.

## Nuovo controllo approfondito sul commit 792ccd2

Un'ulteriore revisione, richiesta dopo il primo rapporto, ha coinvolto tre
agenti con ambiti separati: valvola/perdite/Modbus, MQTT/OTA/Wi-Fi e
RAII/portale/NVS/LED. Il coordinatore ha riesaminato il main, i lock e la
durata delle callback; le modifiche sono state controllate anche da un
secondo revisore.

### Ulteriori difetti confermati

| Area | Interleaving e conseguenza | Correzione e riscontro |
|---|---|---|
| Attivazione valvola | Dopo l'ultimo controllo di `abort_`, un altro core poteva accettare `close(true)` prima della scrittura di K2. Il worker alimentava comunque il motore in apertura fino al controllo successivo. | Controllo finale e attivazione GPIO sotto lo stesso mutex dei comandi. Una regressione con due thread sospende la scrittura GPIO: fallisce sul sorgente precedente e passa su quello corretto. |
| Distruzione Wi-Fi APSTA | Gli handler predefiniti ESP-IDF restano registrati finché sopravvive almeno una netif. Deregistrare gli handler applicativi non impediva a un handler SDK, per esempio `STA_STOP`, di usare STA mentre veniva distrutta e AP era ancora presente. | Rilascio di entrambe le netif sul default event loop, attesa tramite semaforo e deregistrazione finale che attende anche il ritorno del callback. Test con callback SDK sospesa: fallimento sul sorgente precedente, successo dopo la correzione. |
| Telemetria OTA | La generazione era letta dopo lo snapshot OTA. Un manifest aggiornato nel mezzo poteva associare la nuova generazione alla vecchia versione: con stato e percentuale uguali, la versione corretta attendeva il refresh di 30 s. | Lettura della generazione prima di tutti i dati, incluso lo snapshot OTA. Verifica dell'interleaving e revisione incrociata del main; non è un difetto di sicurezza della valvola. |

L'evidenza SDK per il Wi-Fi è nei sorgenti locali ESP-IDF 6.1:
`components/esp_wifi/src/wifi_default.c`, funzioni
`wifi_default_action_sta_stop` e
`esp_wifi_clear_default_wifi_driver_and_handlers`. L'unregister degli eventi
è sincronizzato dal mutex ricorsivo del loop in `components/esp_event/esp_event.c`.
La nuova attesa impone che creazione e distruzione di `WifiManager` avvengano
fuori da qualsiasi callback del default event loop, compresi gli errori della
factory. Il main rispetta questo contratto; il requisito è documentato nell'header.

### Verifiche aggiuntive

- Suite portata a **12 eseguibili**, tutti superati sia normalmente sia con
  **AddressSanitizer**, inclusa la nuova regressione Wi-Fi;
  verifica delle **26 entità MQTT** e dei **100.000 input mutati** mantenuta.
- Rafforzati i test RAII con timeout zero, retry dopo timeout e wraparound
  dei tick, oltre a guasti nelle quattro fasi di inizializzazione UART e
  successiva riapertura senza risorse perse.
- Iniettato un errore in ciascuna delle 18 scritture NVS successive
  all'invalidazione della configurazione; verificato il recupero con default.
  Aggiunti casi di stringhe NVS sovradimensionate e fallback nello stesso buffer.
- Verificato l'ordine di distruzione dei servizi e il percorso di reset:
  nessuna nuova inversione dei mutex rilevata nei percorsi applicativi esaminati.
- Misurati i frame Xtensa: `app_main` 2880 B su stack 12288 B;
  handler HTTP save 1824 B, save NVS 656 B, root 736 B, status 720 B,
  update 240 B e autenticazione 384 B. Lo stack HTTP è 6144 B.
  Sono frame singoli, non una misura del picco della catena di chiamate;
  non dimostrano da soli l'assenza di overflow.
- Build ESP-IDF 6.1 per ESP32-S3 riuscita: immagine `0x10e1a0` byte,
  **74% libero** nello slot OTA da 4 MiB; bootloader verificato.

Le nuove prove differenziali riproducono i due difetti di concorrenza corretti.
Non sono una prova di assenza di ogni race: restano necessari stress su
entrambi i core, riconnessioni e upload interrotti, misura dello stack residuo
e prove elettriche sul dispositivo. Nessun flash eseguito durante il controllo.
