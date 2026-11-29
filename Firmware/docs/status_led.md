# LED di stato

Il dispositivo comunica il proprio stato con un LED RGB WS2812. È l'unica
diagnostica disponibile in cabina, dove non c'è un monitor seriale collegato né,
spesso, copertura di rete: deve essere leggibile a colpo d'occhio, di sfuggita,
attraverso lo sportello di un quadro.

## Criterio

**Il ritmo porta il significato, il colore lo rinforza.** Ogni stato è
riconoscibile dal solo lampeggio; il colore dice a quale famiglia appartiene.

Non è una ridondanza gratuita. La confusione fra rosso e verde riguarda circa un
uomo su dodici, e a luminosità ridotta — necessaria perché il LED non risulti
fastidioso — le tinte miste come ambra, ciano e magenta diventano
indistinguibili fra loro. Un codice affidato al solo colore fallirebbe proprio
nelle condizioni in cui serve.

| Famiglia | Significato |
|---|---|
| **bianco** | avvio |
| **blu** | aspetta: non serve fare nulla |
| **verde** | tutto a posto |
| **rosso** | serve un intervento |

Dentro ogni famiglia i ritmi sono tutti distinti, quindi il colore non è mai
l'unica informazione disponibile.

## Tabella dei codici

| Stato | Colore | Ritmo | Sequenza (ms) | Che cosa significa | Che cosa fare |
|---|---|---|---|---|---|
| `Boot` | bianco | fisso | `1000, 0` | avvio in corso | attendere, dura pochi secondi |
| `Provisioning` | blu | veloce | `120, 120` | AP di configurazione attivo | collegarsi alla rete del dispositivo e aprire `http://192.168.4.1` |
| `Connecting` | blu | doppio lampeggio | `100,100,100,700` | Wi-Fi non ancora associato | attendere; se persiste, credenziali errate o rete assente |
| `Offline` | blu | battito breve | `60, 2940` | Wi-Fi presente, broker MQTT irraggiungibile | verificare broker e credenziali MQTT; il dispositivo funziona lo stesso |
| `Updating` | blu | lento regolare | `400, 400` | aggiornamento firmware in corso, oppure immagine pronta in attesa di riavvio | **non togliere corrente** |
| `Ok` | verde | battito breve | `60, 2940` | tutto a posto, valvola ferma | nulla |
| `ValveMoving` | verde | rapido | `80, 80` | manovra della valvola in corso | attendere, circa 10 s |
| `MeterLost` | rosso | battito lungo | `150, 2850` | il contatore non risponde da oltre 30 s | verificare bus RS485 e alimentazione del contatore: **la protezione perdite è cieca** |
| `Alarm` | rosso | tre impulsi | `150,150,150,150,150,900` | allarme perdita da riconoscere | individuare la perdita, poi dare l'acknowledge da Home Assistant |
| `Fault` | rosso | quasi fisso | `900, 100` | valvola in fault, non inizializzata o feedback GPIO7/GPIO8 incoerente | verificare cablaggio e diagnostica; l’anomalia feedback non impedisce da sola la chiusura forzata |

`Ok` e `Offline` condividono il battito e differiscono solo per il colore: sono
vicini di significato, entrambi «sto funzionando».

### Luminosità

| Famiglia | Scala |
|---|---|
| bianco, blu, verde | 25/255 |
| rosso | 80/255 |

Gli stati normali restano discreti; quelli che chiedono un intervento devono
saltare all'occhio. Si regola con `brightness` e `brightness_alert` in
`StatusLedConfig`.

## Priorità

Gli stati non sono esclusivi: il dispositivo può essere contemporaneamente in
allarme, senza rete e con una manovra in corso. Il LED mostra **il primo** della
lista che si verifica:

```text
Fault  >  Alarm  >  ValveMoving  >  Updating  >  MeterLost
       >  Provisioning  >  Connecting  >  Offline  >  Ok
```

In cima ciò che chiede un intervento, in mezzo ciò che è transitorio, in fondo il
riposo. Due scelte non ovvie:

- `ValveMoving` sta **sopra** le condizioni di rete perché è il riscontro diretto
  a un comando appena dato e dura pochi secondi; sta **sotto** `Alarm` perché
  durante una perdita conta l'allarme, non la manovra che ne consegue.
- `MeterLost` ha una franchigia di 30 s dall'avvio: il primo poll Modbus può
  tardare e un rosso all'accensione sarebbe un falso allarme.

## Dove si cambia

| Cosa | Dove |
|---|---|
| colori delle famiglie | `components/status_led/status_led.cpp`, costanti `kWhite`/`kBlue`/`kGreen`/`kRed` |
| ritmi | stesso file, array `kBoot`, `kOk`, `kAlarm`, … |
| associazione stato → colore | stesso file, `pattern_color()` |
| quali stati sono "allarme" (piena luminosità) | stesso file, `is_alert()` |
| priorità fra stati | `main/main.cpp`, `update_led()` |
| GPIO e luminosità | `main/main.cpp`, `kStatusLedGpio` e `StatusLedConfig` |

`update_led()` è l'**unico** punto che decide cosa mostrare: ricalcola l'intero
stato a ogni chiamata, dal ciclo principale e dalle callback. Non aggiungere
`led->set()` altrove — la ragione è storica e concreta: quando la decisione era
sparsa su sette punti, nessuno riportava il LED a `Ok` dopo una connessione
riuscita, e un dispositivo perfettamente funzionante restava a «sto cercando la
rete» finché la valvola non si muoveva.

## Hardware

LED RGB **WS2812B onboard** della Waveshare ESP32-S3-DEV-KIT-N16R8-U (SKU 34549,
modulo ESP32-S3-WROOM-1U-N16R8), su **GPIO 38**.

> L'ingresso dati del LED è collegato a GPIO 38 tramite R5 = 0 Ω, segnale
> `RGB_CTRL`. Su questa variante **GPIO 48 non comanda il LED**, a differenza di
> altre DevKitC-1: il dato è confermato dalla scheda tecnica in
> [ESP32-S3/Waweshare/](ESP32-S3/Waweshare/). GPIO 38 resta esposto su P2.10, ma
> un segnale applicato a quel pin raggiunge anche il LED.

La temporizzazione del protocollo a un filo è generata dalla periferica **RMT**
tramite il componente `espressif/led_strip` (dipendenza gestita, dichiarata in
`components/status_led/idf_component.yml`). Il task del LED decide soltanto
acceso/spento e colore: un ritardo di scheduling non può corrompere il segnale,
cosa tutt'altro che teorica in un firmware con sei task attivi.

GPIO4 è libero. Il PCB portante usa la devkit Waveshare completa e il suo
WS2812B integrato: non occorre aggiungere un LED esterno. Il pad U1.13 (GPIO38)
(P2.10, GPIO38) può restare senza collegamenti sulla scheda portante;
il percorso GPIO38-R5-LED è già presente nella devkit. Vedere [hardware.md](hardware.md).

Un allarme memorizzato resta visibile anche disabilitando la sorveglianza.
Il LED non certifica che la valvola sia chiusa: la chiusura automatica dipende
dalla configurazione e dall'esito della manovra.
