# Verifica MQTT / Home Assistant — 6 settembre 2026

Nota del 10 settembre 2026: questo rapporto conserva i rilievi alla data della
revisione. Per il dispositivo attuale **Waveshare ESP32-S3-DEV-KIT-N16R8-U**,
cablaggio e configurazione hardware fare riferimento a [hardware.md](hardware.md).
L'aggiornamento del riferimento hardware non costituisce una nuova verifica dei rilievi.

## Esito

La struttura di integrazione è presente, ma non è ancora corretta in tutti i percorsi. Il codice annuncia 20 entità: 16 sensori, uno switch valvola, un binary sensor allarme, un pulsante di riconoscimento e un'entità update firmware.

Verifica statica di `ha_mqtt`, cablaggio in `main`, configurazione, protezione perdite e Wi-Fi, confrontata con documentazione ufficiale e sorgenti Home Assistant consultati nella data indicata. La versione di Home Assistant installata dall'utente non è nota. Nessun collegamento al broker o a un'istanza HA è stato effettuato; non sono stati pubblicati messaggi, azionata la valvola o modificati sorgenti firmware.

## Rilievi

### 1. Alta — MQTT può ritardare la chiusura automatica

In `main/main.cpp:98` l'allarme viene pubblicato prima della richiesta di chiusura a riga 106. `HaMqtt::publish()` (`components/ha_mqtt/ha_mqtt.cpp:271`) usa `esp_mqtt_client_publish()`: l'header del componente installato (`managed_components/espressif__mqtt/include/mqtt_client.h:567`) specifica che la chiamata può bloccare per diversi secondi, anche per timeout di rete. `publish_leak()` esegue quattro pubblicazioni.

Con connessione apparentemente attiva ma rete degradata, la chiusura aspetta il ritorno delle pubblicazioni. Le priorità dei task non eliminano questa dipendenza: il comando non è ancora stato inoltrato all'attuatore.

Correzione: richiedere prima la chiusura e disaccoppiare la telemetria dai task di sicurezza, con accodamento e gestione esplicita degli errori/coda piena. Provare su banco una perdita simulata mentre il broker smette di ricevere.

### 2. Media — unità e classi dei sensori incompatibili

Riferimenti: `components/ha_mqtt/ha_mqtt.cpp:492` e successive chiamate discovery.

| Sensore | Configurazione attuale | Correzione |
|---|---|---|
| Totale, inverso, mese scorso, volume erogazione | `m3`, classe `water` | Unità `m³` |
| Temperatura | `C`, classe `temperature` | Unità `°C` |
| Pressione | `MPa`, classe `pressure` | Convertire il valore in `kPa` (×1000) o `bar` (×10) e cambiare l'unità |
| Portata | `m3/h`, nessuna classe | `m³/h` e classe `volume_flow_rate` |
| Volume erogazione | `water` + `measurement` | Ridefinire la classe di stato in base al contatore di episodio; non usare questa combinazione per statistiche |

Le unità non riconosciute compromettono conversioni, statistiche e selezione del totale acqua nel pannello consumi; non significa necessariamente che tutte le entità spariscano. La portata senza classe può apparire come sensore generico, ma perde la semantica specifica. `MPa` non va sostituito con `mPa`: sono grandezze diverse. Non basta cambiare l'etichetta della pressione senza convertire il valore.

Fonti: [classi sensore e regole statistiche](https://developers.home-assistant.io/docs/core/entity/sensor/), [unità definite nel codice HA](https://raw.githubusercontent.com/home-assistant/core/dev/homeassistant/const.py).

### 3. Media — stato allarme non completamente rappresentato

Il discovery a `components/ha_mqtt/ha_mqtt.cpp:453` riconosce solo `alarm` come ON e `idle` come OFF. Il firmware pubblica anche `flowing` e `disabled`. HA aggiorna il binary sensor soltanto per payload riconosciuti: gli altri non azzerano lo stato precedente.

Scenario: allarme attivo, poi disabilitazione della sorveglianza. Il firmware passa a Disabled e azzera il motivo, mentre il binary sensor può restare ON. Al primo avvio durante erogazione, può restare unknown fino al primo idle/alarm.

Correzione: topic booleano dedicato all'allarme oppure template che mappi tutti gli stati noti. Esporre separatamente la sorveglianza abilitata, per non confondere assenza di allarme e protezione disattivata. Fonte: [MQTT binary sensor](https://www.home-assistant.io/integrations/binary_sensor.mqtt/).

### 4. Media — aggiornamento firmware può restare visualizzato in corso

`components/ha_mqtt/ha_mqtt.cpp:308` invia `in_progress=true` e `update_percentage` solo fra 1 e 99. Negli altri casi omette entrambi, compresi errore, fine aggiornamento e ritorno a idle.

Il consumer HA mantiene gli attributi non presenti nei successivi JSON. Dopo un messaggio al 42%, il messaggio di fallimento contenente soltanto le versioni non azzera la percentuale precedente. Anche un download inizialmente allo 0% non viene indicato esplicitamente come attivo.

Correzione: costruire lo stato a partire dalla fase OTA e inviare esplicitamente `in_progress=false` e `update_percentage=null` quando termina/fallisce. Restano anche i difetti del motore OTA descritti nel rapporto dedicato.

Fonti: [MQTT Update](https://www.home-assistant.io/integrations/update.mqtt/), [gestione degli attributi nel sorgente HA](https://raw.githubusercontent.com/home-assistant/core/dev/homeassistant/components/mqtt/update.py).

### 5. Alta — comandi retained possono azionare nuovamente la valvola

`on_connected()` risottoscrive i topic e `on_data()` (`components/ha_mqtt/ha_mqtt.cpp:207`) non controlla `event.retain`. Un vecchio OPEN conservato dal broker viene rieseguito alla riconnessione, anche dopo una chiusura locale per allarme. Lo stesso problema interessa riconoscimento allarme, abilitazione e OTA.

Le entità HA dichiarate non richiedono comandi retained per default: il caso nasce da pubblicazioni manuali, automazioni o altri client configurati in quel modo. È comunque un difetto di robustezza del ricevitore.

Correzione: rifiutare comandi operativi retained e ripulire consapevolmente eventuali comandi preesistenti. Non confondere questi con discovery e stati retained, che sono utili.

### 6. Media — comando abilitazione senza entità e senza riscontro dedicato

Il dispositivo sottoscrive `leak/enable` (`ha_mqtt.cpp:198`) e gestisce ON/OFF, ma `publish_discovery()` non crea lo switch corrispondente. Manca anche un topic booleano dello stato di abilitazione. L'utente può usare pubblicazioni manuali, ma non trova un controllo scoperto automaticamente.

Inoltre `on_data()` interpreta qualunque payload diverso da OFF come ON e qualsiasi payload su `leak/ack` come riconoscimento (`:244`). Le modifiche ON/OFF passano solo a `LeakGuard::set_enabled()`, senza salvataggio NVS nel ramo `main.cpp:187`: al reboot torna la configurazione persistente precedente.

Correzione: validare ON/OFF/PRESS esattamente, aggiungere stato e discovery dell'abilitazione; decidere e documentare se il comando sia persistente o solo temporaneo.

### 7. Media — valvola in fault può conservare lo switch nello stato precedente

Lo switch rappresenta soltanto open/closed (`ha_mqtt.cpp:438`). Il dispositivo pubblica anche opening, closing, unknown e fault. Questi non corrispondono agli stati configurati dello switch e non descrivono un nuovo ON/OFF.

Il sensore testuale `valve_state` esiste e riporta il dettaglio, ma chi guarda o automatizza solo lo switch può usare uno stato vecchio, specialmente dopo un guasto. Durante una normale manovra il mantenimento dello stato precedente fino al termine può essere accettabile; per fault/unknown serve una politica esplicita.

Correzione: valutare un'entità MQTT valve, oppure rendere il controllo non disponibile/unknown quando lo stato è inaffidabile, mantenendo un sensore di fault separato. Fonte: [MQTT switch](https://www.home-assistant.io/integrations/switch.mqtt/).

### 8. Media — disponibilità del contatore confusa con quella del dispositivo

Tutte le entità condividono `availability`. `publish_meter()` aggiorna i valori sulle letture riuscite; non esiste un'availability specifica del contatore né un controllo di scadenza per quei sensori. Se RS485 si interrompe ma MQTT resta connesso, i valori retained rimangono visibili come disponibili.

La logica locale rileva separatamente il contatore muto, ma non invalida i valori MQTT. Una vecchia portata può quindi sembrare ancora attuale.

Correzione: disponibilità specifica basata sull'ultima lettura riuscita, combinata con quella del dispositivo, oppure una scadenza coerente con l'intervallo di polling e con la politica retain.

### 9. Media — identificativo non validato e JSON costruito senza escaping

Il portale salva `device_id` senza validazione (`provisioning.cpp:225`). Il valore finisce in topic e stringhe JSON tramite `%s`. Spazi o slash violano il formato del node_id discovery; virgolette e backslash possono rendere il JSON invalido. Il salvataggio ammette più caratteri dei 31 effettivamente copiati nella configurazione MQTT (`main.cpp:327`), creando anche possibili collisioni per ID lunghi con prefisso comune.

Correzione: validare l'ID a monte con limite coerente e caratteri `[a-zA-Z0-9_-]`; usare una serializzazione JSON corretta per i testi. Cambiare ID lascia inoltre vecchi discovery retained sul broker, da gestire con una procedura di migrazione. Fonte: [formato discovery](https://www.home-assistant.io/integrations/mqtt/#discovery-messages).

### 10. Media — MQTT non viene avviato dopo una connessione Wi-Fi tardiva

In `main.cpp:292` viene memorizzato l'esito dei primi 30 secondi; a `:322` MQTT viene creato solo se quell'esito è positivo. Se il Wi-Fi arriva successivamente, non esiste un percorso che crei il client. Il dispositivo può essere raggiungibile in rete ma non comparire in HA fino al riavvio.

La gestione Wi-Fi passa inoltre in AP dopo un numero limitato di tentativi; questo comportamento esistente va considerato nelle prove di ripristino della rete.

## Parti coerenti e limiti della verifica

- Topic discovery nella forma prevista e raggruppamento tramite `dev.ids`; abbreviazioni usate, incluse `pl_inst`, `stat_on` e `stat_off`, riconosciute da HA.
- Discovery e stati retained; ripubblicazione discovery e nuove sottoscrizioni a ogni connessione. Il riavvio di HA con broker che conserva i retained è quindi coperto in linea di principio. La mancata sottoscrizione a `homeassistant/status` non è da sola un difetto in questa strategia.
- LWT retained `offline`, pubblicazione `online`, keepalive 30 secondi; availability corretta per la connessione del dispositivo, non per la salute dei singoli sottosistemi.
- OPEN/CLOSE, PRESS e INSTALL sono coerenti fra discovery e parser nei percorsi ordinari.
- Il ciclo principale ripubblica stato valvola/perdite/OTA e diagnostica ogni 30 secondi; non invia però una fotografia completa subito alla connessione, quindi inizialmente può comparire uno stato retained vecchio.
- I valori di ritorno di publish/subscribe non vengono controllati: la verifica end-to-end deve includere errori di pubblicazione/sottoscrizione. Due dispositivi con ID predefinito uguale condividono topic e client ID: l'identità deve essere unica.

Fonte delle abbreviazioni: [sorgente ufficiale HA](https://raw.githubusercontent.com/home-assistant/core/dev/homeassistant/components/mqtt/abbreviations.py).

## Prove da eseguire dopo le correzioni

1. Su broker e HA di prova, verificare creazione delle 20 entità attuali e dei controlli aggiunti; controllare unità e statistiche del totale acqua.
2. Sequenza allarme → disabled → idle → flowing, osservando binary sensor e abilitazione separatamente.
3. Sequenza OTA 0% → 42% → failed e successiva idle, verificando reset della barra.
4. Riavvio HA, riavvio broker, perdita Wi-Fi e connessione tardiva; verificare ripristino discovery e aggiornamento stati.
5. Disconnessione RS485 con MQTT attivo: i valori devono diventare esplicitamente non attuali/non disponibili.
6. Solo su banco con attuatore isolato o simulato: vecchi comandi retained, broker che non riceve più dati e allarme con chiusura automatica. Nessuna di queste prove è stata eseguita nella presente revisione.
