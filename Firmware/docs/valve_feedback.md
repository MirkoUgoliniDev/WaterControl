# Feedback valvola: GPIO7 e GPIO8

## Collegamenti sulla Waveshare N16R8-U

Entrambi gli ingressi sono ora gestiti dal firmware, con la stessa polarità attiva
bassa prevista dai fotoaccoppiatori PC817:

- `FB1_IN` alimenta il LED di U4; il collettore `FB_APERTA` arriva a GPIO7/P1.7.
- `FB2_IN` alimenta il LED di U5; il collettore `FB_CHIUSA` arriva a GPIO8/P1.12.
- GPIO7 usa `ValveConfig::aux_gpio`; GPIO8 usa `aux_complement_gpio`.
- `aux_active_high = false` configura entrambi come ingressi con pull-up.

Il pin GPIO non pilota il fotoaccoppiatore: legge il livello sul collettore.
R2/R4 riportano l'uscita a 3,3 V quando il fototransistor è spento.
La [mappa hardware](hardware.md) descrive alimentazioni e numerazione KiCad.

## Interpretazione della coppia

La tabella usa i livelli elettrici letti dai GPIO, non booleani già invertiti.

| GPIO7 | GPIO8 | Stato feedback | Interpretazione |
|---|---|---|---|
| 0 | 1 | `open_side` | Micro commutato sul lato apertura |
| 1 | 0 | `not_open_side` | Contatto complementare attivo, non prova di chiusura completa |
| 0 | 0 | `both_active` | Entrambi attivi; anomalia se persistente |
| 1 | 1 | `neither_active` | Nessuno attivo; anomalia se persistente, possibile assenza del 24 V o interruzione del circuito |

Il micro Caleffi commuta mediamente all'80% di apertura: i due canali rappresentano
un contatto in scambio, non due finecorsa indipendenti. Un circuito bloccato su una
coppia apparentemente valida non può essere diagnosticato dalla sola tabella.

## Campionamento e filtro

Il task legge la coppia ogni 20 ms, anche a motore fermo. La combinazione deve
restare invariata per `feedback_settle_ms = 400` ms prima di essere accettata.
Durante l'assestamento lo stato è `settling`. La finestra evita di considerare
immediatamente guasti gli overlap dovuti alla commutazione e ai filtri RC.
La durata è un parametro software da confermare al banco sul circuito reale.

Un'anomalia già confermata resta segnalata durante l'assestamento del recupero:
si azzera solo dopo una coppia valida stabile. Un transitorio non deve cancellarla.
Se non è configurato alcun feedback, lo stato è `unavailable`. Il componente
mantiene la possibilità di usare solo `aux_gpio`, ma WaterControl configura entrambi.

## Posizione e manovre

- **Avvio:** posizione `unknown` anche con coppia valida. Il micro non consente di
  distinguere una valvola completamente aperta da una ferma oltre la soglia.
- **Apertura:** una coppia `open_side` stabile avvia il margine residuo di 2,5 s.
  Se il segnale viene perso, la conferma precedente viene scartata. Se manca il
  feedback valido, il motore termina secondo il tempo di corsa e la posizione
  resta `unknown`, anziché pubblicare `open` senza conferma.
- **Chiusura ordinaria:** resta temporizzata a 10 s. Se `open_side` persiste oltre
  metà corsa viene registrato un avviso, ma la corsa prosegue fino al termine: il
  micro è un sensore accessorio e un contatto incollato non deve lasciare la
  valvola a metà in `fault`, non più chiudibile a mano. L'esito è `unknown` se i
  contatti non concordano con il target; `fault` resta riservato al timeout.
- **Chiusura forzata di emergenza:** il feedback non interrompe la corsa a metà;
  il motore esegue il tempo previsto. Se al termine manca `not_open_side`, lo stato
  resta `unknown`. Abort esplicito e timeout rimangono operativi.
- **Fine manovra:** con entrambi gli ingressi configurati, `open`/`closed` vengono
  assegnati solo se il feedback filtrato corrisponde al target. `closed` resta una
  stima basata sulla manovra temporizzata, non una misura del finecorsa.
- **Riposo:** una coppia stabile incompatibile con la posizione precedentemente
  stimata la invalida riportandola a `unknown`. Il recupero elettrico da solo non
  ricostruisce la posizione: serve una manovra.

Il guasto della coppia è distinto da `ValveState::Fault`: viene segnalato, ma non
blocca da solo le richieste di chiusura o la conferma OTA. Tutte le uscite delle
manovre passano comunque dalla diseccitazione dei relè.

## Diagnostica

`ValveActuator::snapshot()` restituisce insieme posizione, feedback e indicatore
di anomalia. La callback segnala sia cambi di posizione sia cambi di feedback.

| Topic MQTT | Contenuto | Entità Home Assistant |
|---|---|---|
| `watercontrol/<device_id>/valve/feedback` | Stato della coppia sopra descritto | Feedback valvola |
| `watercontrol/<device_id>/valve/feedback_fault` | `ON` / `OFF` | Anomalia feedback valvola |

I topic sono retained e vengono inclusi nello snapshot dopo la riconnessione.
L'anomalia confermata usa il pattern LED `Fault`; non significa necessariamente
che una chiusura di emergenza sia impossibile. Posizione e feedback sono esposti
separatamente, senza rinominare le entità preesistenti.

Per recuperare un `ValveState::Fault`, dopo aver verificato il guasto usare il
pulsante Home Assistant **Ripristina guasto valvola**, oppure pubblicare `PRESS`
su `watercontrol/<device_id>/valve/reset_fault` senza retain. Il comando non muove
la valvola: riporta la posizione a `unknown`; occorre poi un comando esplicito
di apertura o chiusura per riacquisirla. Non riconosce gli allarmi perdita e non
cancella la diagnostica dei contatti. Viene rifiutato con allarme latched, manovra
accodata o in corso, riavvio prenotato oppure arresto dei servizi.

## Verifica del software

`tests/host/valve_feedback_test.cpp` verifica le quattro combinazioni, la polarità,
la lettura effettiva di GPIO8 nel modello host, transitori e recupero filtrati,
monitoraggio a riposo, stato iniziale, tempi di manovra, guasti, chiusura forzata
e passaggio del contatore tick attraverso lo zero. I test non azionano hardware.
I test MQTT verificano i topic e la discovery delle nuove diagnostiche.

Prima dell'uso sull'impianto, eseguire le prove fisiche di [testing.md](testing.md),
inclusa la verifica dei due contatti e della risposta dei filtri RC.
