# Revisione del progetto — 25 settembre 2026

Per le verifiche e correzioni successive A1–A3 vedere il
[rapporto avversariale](REVIEW_AVVERSARIALE_2026-09-25.md).

## Aggiornamento: correzioni implementate

I cinque problemi R1–R5 riportati sotto sono stati corretti nel working tree,
con tre agenti e controllo incrociato delle modifiche. Le sezioni successive
conservano i risultati della revisione iniziale: gli scenari errati descrivono
il comportamento precedente alle correzioni.

| Problema | Correzione | Regressione integrata |
|---|---|---|
| R1 | `MeterSilent` resta latched ma permette escalation a perdita e chiusura; ogni gap interrompe l'episodio | `control_regression_test`, `app_interlock_test`: soglie separate, gap ripetuti con/senza tick, sequenza allarme, `close(true)`, interlock fino ad ack |
| R2 | L'ultima destinazione cancella il pending ordinario contrario; dopo acquisizione del worker accoda la destinazione finale | `valve_concurrency_test`: due posizioni iniziali, prima/dopo dispatch, priorità emergenza e stato finale |
| R3 | Timer verificato all'init e mantenuto attivo; retry STA indipendente dall'AP, recupero fallback parziale | `wifi_lifecycle_test`: errori timer/allocazione/configurazione/connect, recupero router, nuove disconnessioni, conteggio tentativi attraverso i tick |
| R4 | Token casuale per server, header obbligatorio per entrambe le POST, controllo Origin se presente, endpoint autenticato `/csrf`, risposte no-store | `provisioning_handler_test`: rifiuto prima di NVS/OTA, token mancante/errato/scaduto, cross-origin, salvataggio e upload validi |
| R5 | Validazione URI prima del commit: solo trasporto MQTT compilato, host/porta validi, IPv6 se abilitato, nessun troncamento silenzioso | `provisioning_input_test`, `provisioning_handler_test`: schemi, sintassi, limiti, IPv6 e assenza effetti collaterali sugli input rifiutati |

La revisione incrociata ha intercettato anche il reset prematuro del conteggio
dei tentativi nella prima implementazione del nuovo timer: ora il reset avviene
solo dopo il fallback e una regressione alterna eventi e tick fino alla soglia.

Il portale richiede JavaScript per inviare il token dai form; i client CLI
devono prima leggere `/csrf` e usare `X-CSRF-Token`. Esempi aggiornati in
[provisioning.md](provisioning.md) e [OTA.md](OTA.md). Le modifiche locali
preesistenti sono state preservate. Nessuna operazione sull'hardware.

### Verifica finale delle correzioni

- Suite completa `tests/host/run.cmd`: **13 eseguibili e 26 discovery passati**, codice 0.
- Suite completa `tests/host/run.cmd --asan`: **passata**, senza segnalazioni AddressSanitizer, codice 0.
- Build ESP-IDF 6.1 da directory nuova `build/verified-fixes`: compilazione completa e successiva ricompilazione delle ultime modifiche riuscite. Aggiornata anche la build standard `build/WaterControl.bin`.
- Immagine finale: **1.109.168 byte**, 74% dello slot OTA ancora disponibile; controlli applicazione e bootloader superati.
- `git diff --check`: superato. Restano avvisi dell'SDK su default Kconfig e dipendenze private Wi-Fi/wpa_supplicant; nessun errore di compilazione.

Log locali in `build/fixes-host.log`, `build/fixes-host-asan.log`,
`build/verified-fixes-build.log`, `build/final-verified-build.log` e
`build/final-default-build.log`. Le riproduzioni iniziali sotto `build/review`
sono storiche: i test di regressione aggiornati sono quelli integrati nel runner.

Non sono stati eseguiti flash, prove elettriche, cicli reali RS485 o prove browser
su scheda. Restano validi i limiti hardware e le scelte di sicurezza elencati
nella revisione iniziale: queste correzioni risolvono R1–R5, non introducono TLS,
Secure Boot o persistenza degli allarmi.

## Esito e perimetro

La revisione ha individuato **cinque problemi da correggere**, tre riprodotti con codice di produzione e stub host e due verificati tramite analisi dei percorsi applicativi. Il problema più urgente impedisce la chiusura automatica dopo il recupero della comunicazione con il contatore. Il superamento dei test esistenti non copre questi scenari.

Versione esaminata: working tree basato sul commit `792ccd2dc1bcd331b30f0aa6c413bdf90727f018`, comprese le modifiche locali già presenti. Nessuna correzione al firmware applicata durante la revisione. Tre agenti hanno esaminato rispettivamente controllo acqua, rete/OTA e risorse/persistenza; il revisore principale ha verificato integrazione, configurazione, prove e consolidamento.

P1 indica un problema da risolvere prima dell'impiego come protezione automatica; P2 un difetto funzionale o di sicurezza da correggere. Non sono livelli di certificazione del prodotto.

## Problemi riscontrati

### R1 — P1: MeterSilent impedisce successive chiusure automatiche

Riferimenti: `components/leak_guard/leak_guard.cpp:139` e `:260`.

`update()` interrompe l'elaborazione quando esiste qualsiasi motivo di allarme. Questo vale anche per `MeterSilent`, che viene generato senza richiedere la chiusura. Quando il contatore torna a rispondere, il timestamp viene aggiornato ma portata, volume e durata non vengono più valutati fino al riconoscimento manuale dell'allarme. La valvola può quindi restare aperta durante una perdita successiva, anche con chiusura automatica abilitata.

Riproduzione eseguita: silenzio di 10 secondi, poi letture valide per quasi 10 minuti a 10 m³/h, consumo di circa 1,636 m³, soglie di 1 minuto e 0,5 m³. Risultato: allarme ancora `MeterSilent`, zero richieste di chiusura. L'allarme resta visibile; il difetto è la sospensione della protezione dopo il ritorno dei dati.

Correzione proposta: separare la memoria dell'allarme diagnostico dalla rilevazione attiva, oppure consentire l'escalation da `MeterSilent` a perdita con richiesta di chiusura. Conservare l'obbligo di riconoscimento senza usarlo per disarmare i criteri di perdita.

Regressione necessaria: perdita di comunicazione, recupero, superamento separato delle soglie temporale e volumetrica, nessun acknowledge intermedio, verifica della chiusura.

### R2 — P2: una chiusura accettata può lasciare eseguire l'apertura pendente

Riferimento: `components/valve_3point/valve_3point.cpp:550-553`.

Il controllo "già a destinazione" considera la posizione corrente senza considerare il comando opposto ancora pendente. Da `Closed`, una sequenza `open(); close();` prima del consumo della richiesta restituisce `ESP_OK` per entrambi i comandi, ma mantiene `Open` in coda. La prova esegue poi il worker e termina con stato `Open`. Esiste il caso simmetrico da valvola aperta.

Il main drena fino a 16 comandi per ciclo e ha priorità maggiore del worker valvola: la sequenza non richiede un uso irrealistico dell'API. Le chiusure forzate degli allarmi seguono un percorso distinto; la prova riguarda i comandi ordinari.

Correzione proposta: prima del ritorno anticipato risolvere anche il lavoro pendente o acquisito dal worker, garantendo che l'ultima richiesta ordinaria determini la destinazione finale e preservando la precedenza delle emergenze.

Regressione necessaria: entrambe le posizioni iniziali, sequenze opposte prima del dispatch e durante l'acquisizione, verifica della destinazione finale oltre ai codici di ritorno.

### R3 — P2: un errore del fallback AP interrompe il recupero Wi-Fi

Riferimento: `components/wifi_manager/wifi_manager.cpp:405-410`.

Dopo l'esaurimento dei tentativi STA, il timer di riconnessione viene avviato soltanto se `start_ap()` ha successo. Un fallimento temporaneo dell'allocazione dell'interfaccia AP lascia STA scollegata, AP assente e timer inattivo. Il ritorno del router non provoca automaticamente nuovi tentativi.

Riproduzione eseguita: codice reale, evento di disconnessione con tentativi esauriti, `esp_netif_new()` fallisce soltanto per AP. Esito: `disconnected, AP absent, recovery timer inactive, state=connecting`.

Correzione proposta: rendere indipendente il recupero STA dal successo dell'AP, ritentare anche il fallback e gestire gli errori dell'avvio timer.

Regressione necessaria: errore allocazione AP e successivo recupero delle risorse/router; errore timer; controllare che i tentativi riprendano senza riavvio.

### R4 — P2: manca la protezione CSRF sul salvataggio configurazione

Riferimenti: `components/provisioning/provisioning.cpp:188`, `:267-286`.

L'handler `/save` verifica Basic authentication e accetta form senza token CSRF o controllo dell'origine. Con browser già autenticato e dispositivo raggiungibile, una pagina di altra origine può tentare un POST con `lclose=0` o un broker diverso. I campi omessi mantengono i valori correnti; quelli forniti vengono salvati e applicati dopo il riavvio protetto.

La vulnerabilità è verificata nel percorso server; non è stata eseguita una prova completa su browser e scheda. Le restrizioni del browser sull'accesso alla rete locale possono influenzare lo scenario. Il rischio di CSRF con credenziali Basic memorizzate è descritto nella [documentazione MDN sull'autenticazione HTTP](https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/Authentication).

Correzione proposta: proteggere le route mutanti con token CSRF e controllo dell'origine, definendo anche il percorso per i client CLI. Una password forte da sola non risolve questo problema.

Regressione necessaria: POST cross-origin rifiutato, salvataggio legittimo consentito, verifica analoga per upload firmware.

### R5 — P2: il portale accetta trasporti MQTT non disponibili

Riferimenti: `components/provisioning/provisioning.cpp:239-240`, `components/ha_mqtt/ha_mqtt.cpp:131-132`, `sdkconfig.defaults:12`, `managed_components/espressif__mqtt/mqtt_client.c:2006-2009`.

Un URI `mqtts://broker:8883` viene salvato senza controllo dello schema, mentre il supporto MQTT TLS è disabilitato nella configurazione effettiva. Il client passa l'URI al componente MQTT; il task termina quando non trova il trasporto. Il portale annuncia il salvataggio riuscito, ma dopo il riavvio telemetria e comandi Home Assistant non funzionano finché si corregge l'indirizzo.

Validazione: lettura del flusso completo, configurazione compilata e implementazione MQTT installata. Nessuna prova di connessione al broker TLS su scheda.

Correzione proposta: rifiutare prima del commit gli schemi e gli URI non utilizzabili. Se si abilita TLS, configurare anche la verifica del certificato del broker.

Regressione necessaria: URI validi, malformati e con ciascuno schema non compilato; nessuna modifica NVS sui valori rifiutati.

## Verifiche eseguite

- `tests/host/run.cmd`: riuscito; 12 eseguibili e verifica delle 26 configurazioni discovery.
- `tests/host/run.cmd --asan`: riuscito, senza segnalazioni AddressSanitizer nelle prove eseguite.
- I test comprendono 100.000 input mutati, parser, frammentazione MQTT, OTA, feedback, interlock, concorrenza simulata, NVS, RAII e teardown Wi-Fi.
- Riproduzioni R1/R2: `build/review/control/repro.cpp`, eseguibili dalla radice con `build\review\control\run.cmd`. Riproducono i difetti mediante assert che confermano il comportamento errato; non sono ancora test di regressione integrati.
- Riproduzione R3: copia in `build/review/wifi/repro.cpp`; `original-run.cmd` va eseguito dalla relativa directory. Lo stub Wi-Fi è quello dei test esistenti con iniezione mirata dell'errore AP. La prova iniziale è stata eseguita nella directory temporanea dell'agente.
- Esito compilazione firmware riportato nella nota finale di questo rapporto.

Il runner emette un avviso locale relativo a `vswhere.exe` ma completa entrambe le esecuzioni con codice 0. Il percorso Visual Studio è fissato a un'installazione Insiders specifica: limita la portabilità della suite.

## Copertura e limiti

| Area | Controlli effettuati | Limiti residui |
|---|---|---|
| Main e interlock | callback, ordine di lifetime, code, riavvio protetto, snapshot, isolamento telemetria, watchdog | nessun test integrato di `app_main` su FreeRTOS reale |
| Contatore e perdite | parser Modbus, ordine word, CRC/eco/retry, soglie, timestamp e latch; confronto con protocollo Panda locale | nessun contatore reale, simulazione non misura affidabilità elettrica/RS485 |
| Valvola | richieste, emergenze, feedback complementare, filtraggio, errori e arresto worker | stato Closed inferito dal tempo, non certificato dal micro ausiliario |
| Wi-Fi e RAII | ownership, inizializzazione parziale, teardown callback, join, SDK locale per timer/task | scheduling dual core e fallimenti del driver richiedono prove target |
| NVS | validazione, marker transazione, ordine scritture, failure paths | fake senza reale power-cut e persistenza flash |
| MQTT/HA | comandi retained/frammentati, discovery, snapshot e retry | stub senza trasporti reali, broker e integrazione HA non avviati |
| OTA e portale | esclusione sessioni, abort/finish, rollback, reboot guard, input/escaping, multipart | nessuna prova browser completa, brownout durante flash o rete TLS reale |
| LED | lettura di task, pattern, rendering e teardown | nessun test dedicato al LED nel runner né verifica del WS2812B |
| Build/hardware documentato | dipendenze bloccate, mappa GPIO, PSRAM Octal, flash e partizioni, documentazione corrente | nessuna nuova revisione elettrica del PCB esterno o certificazione dei componenti |

Le aree senza nuovi findings non sono dichiarate esenti da difetti. Non è stato svolto un audit integrale dei sorgenti di tutte le dipendenze ESP-IDF/managed: sono stati ispezionati i percorsi rilevanti. I documenti PDF di componenti elettrici non costituiscono una verifica del cablaggio montato.

## Rischi e decisioni già presenti nel progetto

- Password amministrativa predefinita derivata dal MAC (`config_store.cpp:287-293`), identità dispositivo pubblica e password AP di default condivisa: non sono segreti adeguati per una rete ostile. Il portale non offre un campo di rotazione della password amministrativa. Il limite è già dichiarato in `docs/provisioning.md`.
- HTTP Basic non cifrato, MQTT senza TLS e OTA HTTP consentito; Secure Boot e firma obbligatoria del firmware non attivi. L'integrità del binario non equivale all'autenticità del produttore. Sono scelte documentate, da rivalutare per installazioni diverse dalla LAN fidata.
- Gli allarmi non sono persistiti. La guard impedisce riavvii applicativi durante un allarme, ma blackout, reset e watchdog la aggirano. Con apertura al boot abilitata si può riaprire dopo un guasto ancora presente. Occorre una decisione esplicita sulla politica di ripartenza.
- La chiusura automatica è disabilitata nei default (`leak_auto_close=false`): il primo avvio non costituisce una protezione che chiude l'acqua autonomamente. Anche il recupero di una configurazione incompleta ritorna ai default.
- Il contatore e il ciclo di sorveglianza vengono avviati dopo l'attesa Wi-Fi, fino a 30 s (`main.cpp:637`, `:683` e seguenti). Questo tempo va incluso nelle prove di ripartenza.
- GPIO15 è cablato ma non gestito. Non esiste il recupero tramite pulsante descritto come futura possibilità.
- Il feedback complementare significa "non aperta", non prova di chiusura completa. Guasti meccanici, assenza alimentazione motore e relè incollati richiedono prove e diagnostica coerenti con questo limite.

## Priorità di intervento e collaudo

Correggere prima R1 e R2 con regressioni, poi R3 e gli handler HTTP/configurazione. Prima dell'uso non presidiato verificare fisicamente chiusura durante perdita, recupero RS485, blackout/reset/brownout, feedback incoerente e manovra interrotta. Ripetere con Wi-Fi e broker assenti e durante upload OTA, misurando tempi dei relè, heap e stack sul target. La compilazione e gli stub host non sostituiscono queste misure.

## Esito build

`idf.py build` con ESP-IDF 6.1 e toolchain locale ha completato con codice 0. Si tratta di build incrementale con rigenerazione CMake: Ninja ha considerato aggiornati gli oggetti applicativi esistenti, senza ricompilazione pulita. Il controllo dimensioni riporta immagine di 1.106.336 byte e 74% libero nello slot OTA da 4 MiB; anche il controllo bootloader passa.

La shell iniziale non aveva l'ambiente ESP-IDF correttamente attivato. Sono stati impostati per il solo processo i percorsi dell'installazione presente (`IDF_TOOLS_PATH=C:\Espressif\tools`, Python nel relativo `python\v6.1\venv`, SDK in `C:\esp\v6.1\esp-idf`, versione e PATH toolchain). Nessuna installazione o modifica permanente dell'ambiente.

Warning osservati: divergenze fra alcuni default Kconfig e i valori già presenti in sdkconfig, dipendenze include private interne a Wi-Fi/wpa_supplicant nell'SDK e mancata generazione dei simboli ROM GDB perché `ESP_ROM_ELF_DIR` non era definita. Quest'ultimo limita il setup di debug generato, non ha impedito il completamento della build. Nessun flash o comando inviato all'hardware.
