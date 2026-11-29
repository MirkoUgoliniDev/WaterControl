# Revisione avversariale OTA — 6 settembre 2026

Nota del 10 settembre 2026: questo rapporto conserva i rilievi alla data della
revisione. Per il dispositivo attuale **Waveshare ESP32-S3-DEV-KIT-N16R8-U**,
cablaggio e configurazione hardware fare riferimento a [hardware.md](hardware.md).
L'aggiornamento del riferimento hardware non costituisce una nuova verifica dei rilievi.

## Esito e perimetro

L'OTA compila, ma presenta difetti di concorrenza, conferma del firmware e coordinamento del riavvio. Prima dell'impiego operativo vanno corretti soprattutto i quattro rilievi ad alta priorità riportati sotto.

Revisione con tre agenti indipendenti: motore OTA e concorrenza; rollback e valvola; ingressi HTTP/MQTT. I risultati sono stati confrontati e verificati sul codice corrente e, per la semantica delle API, sui sorgenti ESP-IDF 6.1 installati in `C:/esp/v6.1/esp-idf`. Le segnalazioni duplicate sono state unite.

Questa è un'analisi statica, con ispezione del codice macchina per lo stack HTTP. Gli scenari sotto sono prove da eseguire, non test già superati o guasti già riprodotti sulla scheda. Non sono stati effettuati upload, flash, interruzioni di alimentazione o manovre della valvola. Nessun sorgente applicativo è stato modificato durante la revisione.

## Difetti confermati nel codice

### 1. Alta — CHECK può bloccare l'OTA fino al riavvio

Riferimenti: `components/ota_update/ota_update.cpp:197`, `:219`, `:149`, `:161`.

`start_from_url()` prenota la sessione e accoda un download nella singola casella di lavoro. `check_manifest()` può sovrascrivere quella casella con un controllo manifest, senza controllare la prenotazione. Il worker esegue CHECK e non attraversa più il ramo che libera `session_busy_`.

Scenario: tenere occupato il worker con un manifest lento; inviare un URL firmware e poi CHECK prima che finisca la lettura. Il download viene perso e successive richieste URL o upload vengono rifiutate fino al reset.

Correzione proposta: coda di lavori o flag separati; un CHECK non deve sostituire un download già accettato. Rifiutare o differire il controllo durante una sessione prenotata.

### 2. Alta — CONFIRM manuale può essere annullato dal rollback automatico

Riferimenti: `main/main.cpp:369`, `:373`, `:384`; `components/ota_update/ota_update.cpp:523`, `:540`.

Il ciclo di verifica controlla `pending_verify()` soltanto all'ingresso. Se durante il ciclo arriva CONFIRM, l'immagine viene marcata VALID ma il ciclo continua. Se rete/contatore non soddisfano il criterio, alla scadenza viene comunque invocato il rollback.

Il sorgente SDK `components/app_update/esp_ota_ops.c:1199` conferma che l'invalidazione può marcare INVALID anche un'immagine già VALID, se esiste uno slot adatto al rollback.

Scenario: nuovo firmware in verifica, contatore scollegato, broker raggiungibile; inviare CONFIRM nei due minuti. La via d'uscita documentata non impedisce il successivo rollback.

Correzione proposta: terminare la verifica quando l'immagine è stata confermata e serializzare conferma e decisione di invalidazione. Un semplice controllo anticipato non elimina la race se CONFIRM arriva durante l'attesa del reboot guard.

### 3. Alta — un secondo download può distruggere l'upload appena completato

Riferimenti: `components/ota_update/ota_update.cpp:464`, `:472`, `:486`.

`push_finish()` libera `session_busy_`, seleziona lo slot per il prossimo boot, poi attende almeno 1,5 secondi prima del riavvio. In quella finestra una richiesta MQTT con URL viene accettata. Il worker può cominciare a cancellare e riscrivere lo stesso slot appena preparato.

L'SDK sceglie la prossima partizione rispetto a quella in esecuzione, non rispetto a quella selezionata per il prossimo boot (`esp_ota_ops.c:966`). La prima sessione è già terminata, quindi il controllo SDK contro sessioni simultanee non protegge questa finestra.

Scenario: completare un upload web e inviare subito un URL MQTT. Il reboot avviato dal percorso HTTP può interrompere la seconda scrittura e perdere l'aggiornamento iniziale. Lo slot in esecuzione resta intatto: non si deduce un brick, ma un aggiornamento fallito con possibile fallback.

Correzione proposta: mantenere la prenotazione fino al riavvio e trattare ReadyToReboot come stato che non accetta altre scritture. Definire esplicitamente anche il comportamento con `reboot_on_success=false`.

### 4. Alta — conferma possibile con valvola non funzionante

Riferimenti: `main/main.cpp:258`, `:375`, `:381`.

Il fallimento di `ValveActuator::create()` viene registrato, ma il criterio di salute verifica soltanto rete e almeno una lettura del contatore. Anche uno stato Fault della valvola viene ignorato.

Scenario: regressione nell'inizializzazione GPIO o nel task dell'attuatore, con contatore e MQTT funzionanti. Il nuovo firmware viene confermato permanentemente pur non potendo comandare la chiusura dell'acqua.

Correzione proposta: richiedere almeno attuatore creato e assenza di fault. Questo non prova il funzionamento meccanico, ma evita di confermare un fallimento software già noto. Non introdurre manovre automatiche di prova senza definirne prima le condizioni operative.

### 5. Media — reboot guard non considera manovre pendenti

Riferimenti: `main/main.cpp:152`; `components/valve_3point/valve_3point.cpp:189`, `:219`, `:338`, `:391`; `components/ota_update/ota_update.cpp:596`.

Il consenso consulta soltanto `is_moving()`, che riconosce Opening e Closing. Durante la pausa minima prima di una nuova manovra, il task può avere già preso in carico una chiusura ma mantenere ancora lo stato precedente. Il reboot viene autorizzato e la richiesta di chiusura può andare persa. Inoltre nuovi comandi non sono esclusi dopo il consenso.

Il timeout di 15 secondi che forza comunque il reset è già documentato: è una scelta esistente, non una nuova scoperta. Il problema aggiuntivo è l'assenza di una preparazione coordinata al riavvio, anche prima del timeout.

Correzione proposta: coordinare lavoro pendente, manovra attiva e ingresso di nuovi comandi; definire come completare una chiusura di sicurezza prima del reboot. I livelli elettrici dei relè durante reset richiedono verifica hardware separata.

### 6. Media — upload riuscito, ma risposta HTTP mai inviata

Riferimenti: `components/provisioning/provisioning.cpp:436`, `:444`; `components/ota_update/ota_update.cpp:485`.

L'handler chiama `push_finish()` prima di costruire la risposta. Con il valore predefinito `reboot_on_success=true`, questa funzione riavvia il dispositivo senza ritornare. Il ritardo di 1,5 secondi non permette di inviare una risposta che non è stata ancora costruita.

Scenario: caricare un firmware valido da browser o curl. Il dispositivo può aggiornarsi, ma il client vede la connessione interrotta invece della conferma, inducendo un nuovo tentativo.

Correzione proposta: separare finalizzazione e richiesta di reboot; inviare la risposta dall'handler, poi far gestire il riavvio a un task, mantenendo prenotata la sessione.

### 7. Media — salute della rete basata sul risultato iniziale

Riferimenti: `main/main.cpp:292`, `:322`, `:375`.

`online` è un valore immutabile ottenuto dall'attesa iniziale di 30 secondi. Se la connessione arriva più tardi durante la verifica, il firmware continua a essere considerato offline e MQTT non viene creato. Una connessione tardiva non può quindi recuperare il controllo di salute.

Inoltre, se MQTT non è stato creato ma `online` era true, l'espressione `!mqtt` considera superata quella parte della verifica.

Correzione proposta: usare lo stato corrente della rete e distinguere MQTT non richiesto da MQTT richiesto ma non inizializzato; gestire l'avvio tardivo del client.

### 8. Media — comandi OTA retained rieseguiti alle riconnessioni

Riferimenti: `components/ha_mqtt/ha_mqtt.cpp:200`, `:217`.

Il client si risottoscrive a `ota/set` a ogni connessione e non controlla `event.retain`. Un vecchio URL retained può avviare nuovamente un'installazione; un vecchio CONFIRM può confermare un firmware futuro quando viene ricevuto in stato pending. L'esito temporale di CONFIRM interagisce anche con il difetto 2.

Scenario: salvare accidentalmente un comando con il flag retained, poi riconnettere il dispositivo. Il comando viene eseguito senza una nuova decisione dell'operatore. Le ACL del broker non prevengono un errore di questo tipo da parte di un client autorizzato.

Correzione proposta: rifiutare i comandi OTA retained e documentare la rimozione di eventuali messaggi già conservati sul topic.

### 9. Media — CHECK può nascondere lo stato di un upload

Riferimenti: `components/ota_update/ota_update.cpp:163`, `:243`, `:298`, `:445`.

Un controllo manifest, manuale o periodico, può girare durante il push HTTP e impostare Checking, poi Idle o Failed. `push_write()` aggiorna la percentuale ma non ripristina Downloading. La telemetria può quindi mostrare riposo o errore del manifest mentre la scrittura firmware continua.

Correzione proposta: differire i controlli durante l'upload oppure separare lo stato del manifest da quello dell'installazione.

### 10. Bassa — alcuni header multipart validi vengono rifiutati

Riferimento: `components/provisioning/provisioning.cpp:367`.

Il controllo di capienza precede la ricerca del separatore fra header e firmware. Se il primo blocco contiene 1500 byte di header incompleto e il successivo 2048 byte con fine header e inizio firmware, l'accumulo viene rifiutato perché 3548 supera 3072, anche se l'header effettivo rientra nel limite. Il form ordinario ha header più corti: il caso riguarda soprattutto nomi file o header lunghi.

Correzione proposta: accumulare soltanto la porzione necessaria a completare gli header, poi trattare separatamente i byte del firmware già ricevuti.

## Rischio da misurare sulla scheda

### Stack del server HTTP quasi esaurito dal solo handler

> **SUPERATO (2026-09-08).** Il rilievo qui sotto si riferisce a un build in cui
> `handle_update()` teneva il buffer di trasferimento sullo stack. Sul binario
> attuale quella funzione ha un frame di 208 byte: il buffer e' gia' su heap.
> Il consumatore era poi diventato `handle_root()` con `char page[2560]`
> (frame di 3216 byte, 52% dello stack httpd); anche quella pagina si compone
> ora sull'heap e il frame e' sceso a 656 byte. Il frame massimo del task httpd
> e' oggi `handle_save()` con 1744 byte su 6144, margine oltre il 60%.
> Misure ripetute per disassemblaggio della ELF corrente.

`components/provisioning/provisioning.cpp:101` assegna 6144 byte al task HTTP. Il disassemblato dell'oggetto di build corrente mostra per `handle_update()` l'istruzione `entry a1, 0x14d0`: frame di 5328 byte. Rimangono nominalmente 816 byte per i chiamanti HTTP e tutte le chiamate annidate, incluse scrittura flash, log e validazione finale.

Il consumo elevato è verificato sul codice macchina. Un overflow effettivo non è stato riprodotto e non viene dichiarato certo.

Intervento proposto: spostare i buffer di trasferimento/accumulo fuori dallo stack, con gestione esplicita del fallimento di allocazione; misurare lo stack minimo libero durante upload raw e multipart, errori e validazione finale. Dimensionare lo stack sulla misura, non solo aumentando alla cieca il valore.

## Controlli e limiti già noti

- Il `sdkconfig` effettivo abilita rollback e partizioni custom; i due slot da `0x1E0000` byte sono allineati, non sovrapposti e contenuti nei 4 MB. Il firmware della build precedente entra nello slot.
- La normale segmentazione TCP non dimostra un bug nella singola lettura manifest: `esp_http_client_read()` dell'SDK cicla internamente. Restano limiti di dimensione e parsing, già in parte documentati.
- HTTP non autenticato, controllo accessi affidato al broker, assenza di firma e downgrade tramite confronto per disuguaglianza sono scelte/limiti già dichiarati in `docs/OTA.md`.
- HTTPS richiede configurazione CA/bundle nel client: l'implementazione attuale non la fornisce. Il riferimento a GitHub Releases nella documentazione non equivale a supporto funzionante immediato.
- La procedura di rilascio che cambia soltanto `sdkconfig.defaults` va verificata: con un `sdkconfig` già presente occorre aggiornare la configurazione effettiva. Controllare la versione realmente incorporata nel binario prima di pubblicare il manifest.

## Ordine di intervento e prove di accettazione

1. Correggere serializzazione dei lavori e prenotazione fino al reboot. Provare manifest lento + URL + CHECK e upload completo + URL immediato.
2. Coordinare CONFIRM/rollback e rafforzare il criterio di salute. Provare contatore scollegato + CONFIRM, attuatore non inizializzato, MQTT non creato e Wi-Fi tardivo.
3. Coordinare il reboot con la valvola. Provare una chiusura già accodata durante la pausa fra manovre e un comando che arriva mentre termina l'OTA.
4. Separare risposta HTTP e reboot, misurare lo stack, rifiutare comandi retained. Provare upload raw/multipart, interruzione della connessione, firmware corrotto e immagine troppo grande.
5. Sul banco, con carichi sicuri, interrompere alimentazione durante scrittura e primo boot. Verificare slot avviato, conferma, rollback e stato dei relè. Queste prove non sono state eseguite in questa revisione.
