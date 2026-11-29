# Portale di configurazione

Il portale HTTP richiede autenticazione per tutte le route: `/`, `/status`,
`/save`, `/update`, `/confirm` e `/csrf`. Il browser mostra la richiesta di credenziali.

- Utente: `admin`.
- Password: valore NVS `adm_pass`; se non impostato, il boot genera la password
  `wc-` seguita dagli ultimi tre byte del MAC e la mostra nel log seriale.
- La password del portale e quella dell'access point Wi-Fi sono distinte.
  L'AP di configurazione (`WaterControl-Setup-<MAC>`) usa WPA2 con password
  `watercontrol`, uguale per tutti i dispositivi.
- Il form non ha ancora un campo per cambiare la password del portale ne' per
  l'URL del manifest OTA (`ota_url`), `valve_open_on_boot` (`vlv_boot`) e il
  periodo di lettura del contatore (`mtr_poll`): restano ai valori in NVS.
- Esempio CLI: `curl --user admin http://192.168.4.1/status` richiede la password
  in modo interattivo, senza includerla nel comando salvato nella cronologia.

L'autenticazione Basic su HTTP non cifra il traffico. Il portale resta un
servizio per la rete locale fidata; la password predefinita derivata dal MAC
non sostituisce una credenziale segreta scelta dall'installatore.

> **Limite noto (revisione 2026-10-25).** Le ultime sei cifre del MAC sono
> pubbliche: compaiono nell'SSID dell'AP, nell'hostname DHCP e nei topic MQTT.
> Chi e' in LAN, o in portata radio mentre l'AP e' attivo, puo' quindi
> ricavare la password del portale e caricare un firmware non firmato. Fino a
> una password casuale e modificabile dal portale, usare il dispositivo solo
> su una rete fidata e non lasciarlo in ripiego AP senza sorveglianza.

Le due route POST richiedono inoltre l'header `X-CSRF-Token`. Il token casuale
viene rigenerato quando il server riparte; il portale lo invia automaticamente
con JavaScript, sia durante il salvataggio sia durante l'upload. Dopo un riavvio
ricaricare la pagina. Se la richiesta contiene `Origin`, deve corrispondere
all'origine HTTP del dispositivo. Le risposte contenenti il token non vengono
memorizzate in cache; non è abilitato l'accesso CORS da altre origini.

Per un client CLI, ottenere prima il token da `GET /csrf` autenticato e poi
inviarlo nell'header. Esempio Bash per cambiare il broker; `curl --user admin`
richiede la password interattivamente a ogni comando:

```bash
csrf=$(curl --fail --silent --show-error --user admin http://192.168.4.1/csrf)
curl --fail --show-error --user admin -H "X-CSRF-Token: $csrf" \
     --data-urlencode 'muri=mqtt://homeassistant.local:1883' \
     http://192.168.4.1/save
unset csrf
```

Un POST senza token valido viene rifiutato prima di scrivere la configurazione
o iniziare un aggiornamento. Il token non va inserito nell'URL.

## Identità e nome del dispositivo

Ogni scheda ha due identificativi distinti:

| Campo | Esempio | Modificabile | Uso |
|---|---|---|---|
| ID dispositivo | `watercontrol_aabbcc112233` | No, deriva dal MAC STA | Client ID e topic MQTT, `ids` e `unique_id` di Home Assistant |
| Nome dispositivo | `Acqua giardino` | Sì, campo `dname` del portale | Nome mostrato in Home Assistant |

- L'ID si ricalcola dal MAC a ogni avvio e non viene letto da NVS: la vecchia
  chiave `device_id` resta ignorata. Il portale lo mostra in sola lettura e
  rifiuta un campo `devid` nel form.
- Il nome (chiave NVS `dev_name`, default `WaterControl`) accetta da 1 a 47
  byte UTF-8, anche con spazi e accenti. Non può essere composto solo da spazi
  né contenere caratteri di controllo. Due schede con lo stesso nome non
  entrano in conflitto: Home Assistant le distingue per ID.
- Rinominare mantiene lo stesso dispositivo e le stesse entità in Home
  Assistant; il nuovo nome viene applicato con il riavvio che segue `/save`.
- Hostname DHCP: `watercontrol-aabbcc112233`. AP di configurazione:
  `WaterControl-Setup-aabbcc112233`. Con più schede, l'AP indica quale si sta
  configurando.

L'ID predefinito del firmware precedente era già derivato dal MAC. Una scheda
che lo usava mantiene quindi le stesse entità in Home Assistant. Solo un ID
modificato a mano cambia dopo l'aggiornamento: le vecchie entità restano
orfane e vanno eliminate da Home Assistant.

La build attuale supporta il trasporto broker `mqtt://`; indirizzi con schemi
non disponibili (`mqtts://`, `ws://`, `wss://`), sintassi non valida o lunghezza
eccessiva sono rifiutati prima del salvataggio. Le credenziali MQTT vanno nei
campi utente/password, non nell'URI.

Il salvataggio serializza l'intera transazione NVS rispetto ai comandi MQTT
che modificano l'abilitazione della protezione perdite. Un comando concorrente
riceve un errore di occupato e non blocca il ciclo di controllo aspettando la
scrittura del form. I valori numerici malformati, non finiti, fuori dominio o
con overflow vengono rifiutati. Le stringhe sono limitate prima della copia;
HTML e JSON vengono codificati per preservare virgolette e caratteri speciali.

I riavvii richiesti dal portale passano sempre dal coordinatore OTA e dalla
sua verifica di sicurezza. Se il coordinatore non è disponibile, `/save`
rifiuta la richiesta: non esiste più un riavvio diretto che aggiri la verifica.

Le impostazioni persistite vengono validate anche chiamando `save()` fuori dal
portale. Un errore nell'invalidazione preventiva della configurazione interrompe
il salvataggio prima di modificare altri campi; il distruttore di `ConfigStore`
chiude l'handle senza effettuare commit impliciti.

Se `cfg_ok` manca o vale falso, il boot scarta l'intero insieme di impostazioni
non confermate: ripristina i default, disabilita l'apertura automatica e avvia
l'AP di recupero. Conserva la password del portale e rigenera l'identità di
fabbrica dal MAC. Questo vale anche migrando da un firmware privo di `cfg_ok`:
serve riconfigurare e salvare il dispositivo dal portale.

Il reset finale usa una barriera rispetto alle scritture NVS. Il server può
interrompere le ricezioni quando viene distrutto; i corpi `/save` e `/update`
hanno inoltre limiti complessivi di ricezione di 10 e 120 secondi, oltre ai
timeout per singola lettura della socket.

I test host coprono parser numerici, codifica HTML/JSON, errori di allocazione,
cleanup UART/GPIO e handshake di terminazione dei task. Le prove di concorrenza
SMP, disturbi elettrici e disconnessione Wi-Fi durante un aggiornamento richiedono
anche esecuzione sulla scheda ESP32-S3.
