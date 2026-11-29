# Aggiornamento firmware OTA

Documento operativo per l'aggiornamento over-the-air di WaterControl sulla
**Waveshare ESP32-S3-DEV-KIT-N16R8-U** (WROOM-1U-N16R8, ESP-IDF 6.1).
La configurazione usa Flash 16 MB e PSRAM 8 MB Octal; il LED integrato su GPIO38
segnala gli stati OTA. Riferimento: [hardware.md](hardware.md).

Componente: [`components/ota_update/`](../components/ota_update/)

---

## 1. In breve

Il dispositivo puo' essere aggiornato in tre modi, pensati per situazioni diverse:

| # | Innesco | Quando serve |
|---|---------|--------------|
| 1 | Bottone "Installa" in Home Assistant | uso normale, a impianto funzionante |
| 2 | URL pubblicato su MQTT | sviluppo e prove |
| 3 | Upload di un file dal browser | rete degradata, Home Assistant giu', dispositivo in provisioning |

Tutti e tre finiscono nello stesso posto: l'immagine viene scritta sulla
**partizione applicativa inattiva**, il bootloader viene puntato su quella, il
dispositivo si riavvia e **deve dimostrare di funzionare** entro due minuti,
altrimenti il bootloader torna da solo alla versione precedente.

---

## 2. Mappa della flash

Definita in [`partitions.csv`](../partitions.csv). Flash da 16 MB.

```
0x000000 - 0x008000   bootloader
0x008000 - 0x009000   tabella partizioni
0x009000 - 0x00F000   nvs        24 KB   configurazione persistente
0x00F000 - 0x011000   otadata     8 KB   quale slot avviare + stato rollback
0x011000 - 0x012000   phy_init    4 KB   taratura radio
0x020000 - 0x420000   ota_0    4096 KB   slot applicativo A
0x420000 - 0x820000   ota_1    4096 KB   slot applicativo B
0x820000 - 0x1000000  storage  8064 KB   LittleFS/SPIFFS (log, pagine web)
```

> Fino al 2026-09-08 la tabella copriva solo i primi 4 MB: il `sdkconfig`
> dichiarava gia' 16 MB e gli altri 12 restavano inutilizzati. Chi aggiorna un
> dispositivo con la vecchia mappa deve fare `idf.py erase-flash` al primo flash:
> la configurazione in NVS viene persa e il dispositivo riparte in provisioning.

Note:

- `ota_0` parte a `0x20000` e non subito dopo `phy_init` perche' le partizioni di
  tipo `app` devono cominciare su multipli di 64 KB. I 56 KB fra `0x12000` e
  `0x20000` sono persi per allineamento.
- **4 MiB per slot.** La dimensione dell'immagine e il margine disponibile
  vengono verificati e stampati da `idf.py build`; confrontarli con lo slot
  da `0x400000` byte, non con il precedente layout della flash.
  Se un giorno l'immagine superasse la dimensione dello slot, `push_begin()`
  rifiuta l'upload con `ESP_ERR_INVALID_SIZE` e il download da URL fallisce in
  `esp_https_ota_begin()`.
- Cambiare questa tabella richiede `idf.py erase-flash` al flash successivo: la
  configurazione in NVS viene persa e il dispositivo riparte in provisioning.

---

## 3. Il rollback

Abilitato in [`sdkconfig.defaults`](../sdkconfig.defaults):

```
CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y
```

### Come funziona

Un firmware installato via OTA parte in stato `ESP_OTA_IMG_PENDING_VERIFY`. Ha
**un solo avvio** per confermarsi. Se non chiama
`esp_ota_mark_app_valid_cancel_rollback()`, al riavvio successivo il bootloader
marca l'immagine come invalida e riavvia sullo slot precedente.

### Il criterio di conferma

Sta nel ciclo principale di [`main/main.cpp`](../main/main.cpp):

```
ogni secondo, mentre l'immagine e' pending verify:
    piena   = Wi-Fi connesso E MQTT presente e connesso
              E lettura contatore valida e recente
              E valvola presente e non in Fault
    ridotta = dispositivo raggiungibile (STA con IP oppure AP di configurazione)
              E valvola presente e non in Fault

    piena   dopo almeno 5 s   -> conferma
    ridotta dopo almeno 120 s -> conferma, con avviso nel log
    nessuna delle due entro 600 s -> richiedi rollback protetto
```

**Non basta arrivare a `app_main`.** Il criterio ridotto chiede cio' che il
rollback esiste per proteggere: valvola non in Fault, ciclo di sicurezza vivo
e dispositivo raggiungibile dal portale per correggere. Broker e contatore
assenti non sono attribuiti al nuovo firmware: con il solo criterio pieno un
broker in riavvio, un contatore scollegato o un DHCP lento nei primi due
minuti producevano il rollback a ogni installazione, e l'upload dal browser
"con Home Assistant giu'" non poteva mai completarsi. I tempi decorrono
dall'avvio del ciclo di controllo, dopo l'inizializzazione dei servizi. Il
riavvio richiesto a 600 s puo' essere rinviato dalla guard di sicurezza.

### Via d'uscita manuale

Il criterio include hardware **esterno** al firmware. Se il cavo RS485 e'
staccato o il contatore e' guasto, il criterio automatico non potra' mai essere
soddisfatto e **ogni aggiornamento verrebbe respinto** anche con un firmware
perfetto.

Per questo esiste una conferma manuale, via MQTT:

```bash
mosquitto_pub -t watercontrol/watercontrol/ota/set -m "CONFIRM"
```

oppure dal portale, che non dipende dal broker: la pagina principale mostra il
pulsante **Conferma firmware** finche' l'immagine e' in attesa, e da riga di
comando:

```bash
TOKEN=$(curl -s -u admin:PASSWORD http://192.168.1.77/csrf)
curl -u admin:PASSWORD -X POST -H "X-CSRF-Token: $TOKEN" http://192.168.1.77/confirm
```

Va usata solo quando si sa che il firmware e' corretto e il fallimento della
verifica dipende da un guasto hardware indipendente. Se non si raggiunge il
dispositivo nemmeno dal portale, resta il flash via USB.

### Riavvio protetto

`esp_restart()` non esegue alcun distruttore C++: e' un reset immediato. Un
reset a meta' manovra della valvola lascerebbe i rele' in uno stato deciso dal
caso invece che dal firmware.

Ogni riavvio OTA o del portale interroga prima `RebootGuard`: non devono
esserci allarmi memorizzati, comandi in esecuzione o pendenti, oppure manovre
attive. Una seconda barriera `RebootCommit` ricontrolla le condizioni e mantiene
il lock fino al reset, anche rispetto ai salvataggi NVS. Se il consenso manca,
il riavvio viene rinviato e ritentato: non viene forzato dopo un timeout.
Un'immagine `PENDING_VERIFY` non viene confermata da una richiesta di riavvio.

Resta una finestra **hardware** non copribile via software: fra il reset e il
momento in cui `gpio_config()` riprende il controllo dei pin, i pad passano per
lo stato di boot della ROM. Vanno previsti **pull-down esterni sui pin di
comando dei rele'** perche' quella finestra sia sicura.

---

## 4. Innesco 1 — bottone in Home Assistant

### Cosa vede l'utente

Il dispositivo pubblica il discovery di una entity `update` con
`device_class: firmware`. Nella scheda del dispositivo compare "Installa" quando
la versione annunciata differisce da quella installata, con barra di
avanzamento durante lo scaricamento.

### Il manifest

Il dispositivo legge periodicamente un JSON da un URL configurabile:

```json
{"version": "1.1.0", "url": "http://homeassistant.local:8123/local/WaterControl.bin"}
```

L'URL e' salvato in NVS con chiave `ota_url` (campo `ota_manifest_url` in
`WaterControlSettings`). Il portale non ha ancora un campo per impostarlo: senza
URL il controllo periodico e' spento e restano disponibili l'URL diretto via
MQTT (`ota/set`) e l'upload dal browser.

Cadenza dei controlli: **60 secondi dopo l'avvio**, poi ogni
`check_interval_h` ore (default 24). Impostare `check_interval_h = 0` disattiva
il controllo periodico, lasciando attivi solo gli inneschi manuali.

### Dove mettere i file

Il modo piu' semplice con Home Assistant e' la sua cartella `www/`, che viene
servita su `/local/`:

```
config/www/WaterControl.bin      ->  http://homeassistant.local:8123/local/WaterControl.bin
config/www/WaterControl.json     ->  http://homeassistant.local:8123/local/WaterControl.json
```

Va bene qualunque altro server HTTP: un NAS, un container nginx, GitHub Releases.

### Confronto delle versioni

Il confronto e' una **disuguaglianza di stringhe**, non un ordinamento semantico:

```cpp
std::strcmp(latest_version_, running_version()) != 0
```

Qualunque differenza — anche una versione piu' vecchia — viene segnalata come
"aggiornamento disponibile". E' voluto: permette di forzare un downgrade
riportando indietro il manifest, utile se una versione va ritirata.

---

## 5. Innesco 2 — URL diretto via MQTT

Sullo stesso topic del bottone, un payload che comincia per `http` viene trattato
come URL da scaricare subito, saltando il manifest:

```bash
mosquitto_pub -h homeassistant.local \
  -t watercontrol/watercontrol/ota/set \
  -m "http://192.168.1.50:8000/WaterControl.bin"
```

Flusso tipico di sviluppo:

```bash
# 1. compila
idf.py build

# 2. servi la cartella build
cd build && python -m http.server 8000

# 3. innesca (l'IP e' quello del PC, non del dispositivo)
mosquitto_pub -t watercontrol/watercontrol/ota/set \
  -m "http://192.168.1.50:8000/WaterControl.bin"
```

Payload speciali sullo stesso topic:

| Payload | Effetto |
|---------|---------|
| `INSTALL` | installa la versione annunciata dal manifest |
| `CHECK` | rilegge subito il manifest, senza aspettare il ciclo |
| `CONFIRM` | conferma manualmente l'immagine, annullando il rollback |
| `http://...` | scarica da questo URL |

---

## 6. Innesco 3 — upload dal browser

`POST /update` sul server HTTP del dispositivo, lo stesso di
[`components/provisioning/`](../components/provisioning/) che serve la pagina di
configurazione.

### Dal browser

Aprire l'indirizzo del dispositivo (`http://192.168.4.1` in provisioning, oppure
l'IP sulla LAN), scorrere fino a "Aggiornamento firmware", scegliere il `.bin` e
premere "Carica e riavvia". Il portale usa JavaScript per aggiungere il token
CSRF all'upload; dopo il riavvio del dispositivo ricaricare la pagina.

### Da riga di comando

L'endpoint accetta anche il binario nudo, senza involucro multipart. Prima
ottenere il token CSRF con autenticazione e inviarlo nell'header (esempio Bash):

```bash
csrf=$(curl --fail --silent --show-error --user admin http://192.168.1.77/csrf)
curl --fail --show-error --user admin -H "X-CSRF-Token: $csrf" \
     --data-binary @build/WaterControl.bin \
     http://192.168.1.77/update
unset csrf
```

### Perche' esiste

E' l'unica via quando MQTT non e' raggiungibile: broker giu', Home Assistant
spento, oppure dispositivo in modalita' provisioning (Wi-Fi non configurato,
quindi nessuna connessione al broker). Il server di configurazione resta attivo
**anche quando il dispositivo e' online**, proprio per questo.

### Come viene interpretato il corpo

Il browser manda `multipart/form-data`. Il parser non cerca il boundary dentro il
flusso — su un buffer a blocchi sarebbe fragile — ma calcola la lunghezza esatta
del firmware:

```
firmware_len = content_length - header_multipart - (len(boundary) + 8)
```

dove `header_multipart` e' la distanza fino al primo `\r\n\r\n` e il terminatore
finale e' `\r\n--<boundary>--\r\n`. Se il `Content-Type` non contiene
`boundary=`, il corpo viene trattato come binario grezzo.

---

## 7. Topic MQTT

Con `device_id` = `watercontrol` (configurabile):

| Topic | Direzione | Contenuto |
|-------|-----------|-----------|
| `watercontrol/watercontrol/ota/set` | comando | `INSTALL`, `CHECK`, `CONFIRM`, oppure un URL |
| `watercontrol/watercontrol/ota/state` | stato | JSON per la entity `update` di HA |
| `watercontrol/watercontrol/ota/status` | stato | stringa leggibile dello stato interno |

### Formato di `ota/state`

A riposo:

```json
{"installed_version": "1.0.0", "latest_version": "1.1.0"}
```

Durante lo scaricamento:

```json
{"installed_version":"1.0.0","latest_version":"1.1.0","in_progress":true,"update_percentage":42}
```

Se `latest_version` non e' nota (manifest mai letto o non configurato), viene
ripetuta `installed_version`: altrimenti Home Assistant mostrerebbe un
aggiornamento inesistente.

### Valori di `ota/status`

`idle`, `checking`, `downloading`, `ready_to_reboot`, `pending_verify`, `failed`.

---

## 8. Procedura di rilascio

> **Dipendenza MQTT.** In ESP-IDF 6.0 il componente MQTT e' stato rimosso dal
> core ed e' diventato un managed component. Il progetto lo dichiara in
> [`components/ha_mqtt/idf_component.yml`](../components/ha_mqtt/idf_component.yml)
> come `espressif/mqtt`, e il Component Manager lo scarica in
> `managed_components/` alla prima configurazione. Serve accesso di rete al
> primo build; poi resta in cache.


```bash
# 1. aggiornare la versione
#    CMakeLists.txt -> set(PROJECT_VER "1.1.0")
#    (non sdkconfig.defaults: con sdkconfig gia' presente non viene riletto)

# 2. compilare
. C:\esp\v6.1\esp-idf\export.ps1
idf.py build

# 3. verificare che l'immagine stia nello slot (4096 KB)
idf.py size
#    riferimento: a ottobre 2026 l'immagine e' ~1090 KB (27 % dello slot)

# 4. pubblicare il binario
cp build/WaterControl.bin  <cartella www di Home Assistant>/

# 5. aggiornare il manifest
cat > <cartella www>/WaterControl.json <<EOF
{"version": "1.1.0", "url": "http://homeassistant.local:8123/local/WaterControl.bin"}
EOF

# 6. (facoltativo) forzare il controllo invece di attendere il ciclo
mosquitto_pub -t watercontrol/watercontrol/ota/set -m "CHECK"
```

La versione in `PROJECT_VER` (`CMakeLists.txt`) e quella nel manifest **devono
coincidere**: il dispositivo confronta la stringa del manifest con quella
compilata nel binario. Se differiscono, dopo l'aggiornamento Home Assistant
continuera' a segnalare un aggiornamento disponibile all'infinito.

---

## 9. Diagnosi dei problemi

| Sintomo | Causa probabile |
|---------|-----------------|
| HA segnala aggiornamento anche dopo averlo installato | `PROJECT_VER` in `CMakeLists.txt` diversa dalla `version` del manifest |
| `esp_https_ota_begin` fallisce con URL `http://` | manca `CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP=y` |
| `nessuna partizione OTA disponibile` | il dispositivo gira con la tabella partizioni vecchia: serve `idf.py erase-flash` e riflash via USB |
| L'upload finisce ma il dispositivo riparte sulla versione vecchia | verifica non superata: guardare i log per `verifica fallita: rete o contatore non funzionanti` |
| Rollback continuo a ogni aggiornamento | valvola in Fault o dispositivo mai raggiungibile per 10 minuti: nessun criterio di conferma soddisfatto (vedi sezione 3); confermare dal portale con `POST /confirm` se il firmware e' corretto |
| `immagine rifiutata` | binario troncato, o compilato per un target diverso da esp32s3 |
| `manifest malformato` | il JSON deve contenere i campi `version` e `url` come stringhe |

### Log utili

```bash
idf.py -p COM<X> monitor
```

Tag da seguire: `ota_update`, `provisioning`, `WaterControl`.

Comandi di ispezione:

```bash
# quale slot e' attivo e in che stato
idf.py -p COM<X> monitor    # cercare "partizione attiva" all'avvio

# tornare a uno stato pulito
idf.py -p COM<X> erase-flash
idf.py -p COM<X> flash
```

---

## 10. Sicurezza — limiti noti

Questa sezione elenca i limiti **consapevoli** dell'implementazione attuale.
Vanno valutati rispetto al contesto di installazione (rete domestica).

### Autenticazione degli inneschi

Il portale, incluso `POST /update`, richiede utente `admin` e password del
dispositivo: vedere [provisioning.md](provisioning.md). Basic HTTP non cifra
le credenziali e la password bootstrap derivata dal MAC non e' un segreto.
Il comando MQTT dipende dalle credenziali e dalle ACL del broker: un broker
che permette pubblicazioni anonime permette anche l'invio dei comandi OTA.
L'autenticazione del portale non verifica la provenienza del binario.

### L'immagine non e' firmata

Non c'e' verifica di firma crittografica ne' di hash. Il bootloader controlla
solo il **checksum** dell'immagine: rifiuta un binario **corrotto**, non un
binario **ostile**.

Detto altrimenti: senza Secure Boot, "immagine valida" significa soltanto "non
corrotta", **non** "proveniente da chi dice di essere". Un binario malevolo ma
ben formato, compilato con lo stesso toolchain, passa ogni controllo.

ESP-IDF offre Secure Boot v2 (firma RSA/ECDSA verificata dal bootloader) e Flash
Encryption. Non sono attivi. Attivarli e' una decisione irreversibile
(bruciano eFuse) e va presa consapevolmente.

### Il trasporto e' in chiaro

`CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP=y` permette URL `http://`. E' una scelta
deliberata per servire il firmware dalla LAN senza gestire certificati, ma
significa che un attaccante in posizione di man-in-the-middle sulla rete locale
puo' sostituire il binario in transito.

Per passare a HTTPS: rimuovere quel flag, servire il firmware da un server con
certificato valido, e fornire il certificato CA in
`esp_http_client_config_t::cert_pem`.

---

## 11. File coinvolti

| File | Ruolo |
|------|-------|
| [`components/ota_update/ota_update.hpp`](../components/ota_update/ota_update.hpp) | interfaccia pubblica, stati, configurazione |
| [`components/ota_update/ota_update.cpp`](../components/ota_update/ota_update.cpp) | download, scrittura flash, manifest, rollback |
| [`components/provisioning/provisioning.cpp`](../components/provisioning/provisioning.cpp) | `handle_update` — innesco 3 |
| [`components/ha_mqtt/ha_mqtt.cpp`](../components/ha_mqtt/ha_mqtt.cpp) | topic `ota/*`, entity `update` di HA |
| [`main/main.cpp`](../main/main.cpp) | cablaggio e criterio di conferma del rollback |
| [`partitions.csv`](../partitions.csv) | due slot applicativi + otadata |
| [`sdkconfig.defaults`](../sdkconfig.defaults) | rollback, HTTP consentito, versione |

---

## 12. Revisione avversariale

La revisione del 10 settembre 2026, con secondo passaggio incrociato, e' raccolta
nel [rapporto RAII e concorrenza](REVIEW_RAII_CONCURRENCY_2026-09-10.md).
Include sessioni URL/upload esclusive, protezione dell'immagine pronta al boot,
callback fuori dai mutex, ownership degli handle HTTP/HTTPS e barriera finale
fra consenso e reset. I test OTA host ora passano anche con AddressSanitizer.

Restano necessari il collaudo sul dispositivo, la protezione elettrica dei
comandi durante reset e una valutazione della fiducia nella rete e nel binario.
