# valve_3point

Scheda di riferimento: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**.
Nel firmware K1 usa GPIO5/P1.5, K2 GPIO6/P1.6 e il feedback GPIO7/P1.7.
Il secondo feedback GPIO8/P1.12 è letto e confrontato con GPIO7 ogni 20 ms, anche a riposo.
Vedere la [mappa hardware](../../docs/hardware.md).

Controllo RAII con macchina a stati per valvola motorizzata con **comando a 3 punti**
(3 contatti), tipo **Caleffi serie 644** — riferimento di progetto: `644248`
(1/2", 24 V~, 8 VA, manovra 10 s, microinterruttore ausiliario).

Sostituisce concettualmente `valve_control`, che modella un singolo relè on/off e
non è adatto a un attuatore a 3 punti.

## Topologia relè richiesta — interlock strutturale

L'attuatore ha un comune e due ingressi (APRI / CHIUDI) che **non devono mai
essere alimentati insieme**. Invece di due relè indipendenti con interlock a
contatti incrociati, il componente assume questo schema:

```
                      K2 (SPST, enable)
   24V~ L ─────────────/ ───────┬──────────────────┐
                                │                  │
                          K1 (SPDT, selettore direzione)
                            COM ─┬── NC ──────► filo CHIUDI
                                 └── NO ──────► filo APRI
   24V~ N ──────────────────────────────────────► filo COMUNE
```

APRI e CHIUDI sono i **due poli dello stesso deviatore**: è fisicamente
impossibile alimentarli insieme, indipendentemente da bug software, glitch dei
GPIO al boot o brown-out. In più K1 commuta sempre a vuoto (con K2 diseccitato),
quindi non forma arco e i contatti durano.

Relè previsti: bobina **12 V DC**, pilotata dall'ULN2003A sul lato 12 V tramite i
fotoaccoppiatori PC817 U6/U7 (GPIO alto = relè eccitato). Per K1 serve un
deviatore SPDT/1CO; per K2 serve un contatto SPST-NO oppure SPDT usato come
SPST-NO. Sulla scheda ci sono due **Fujitsu/Takamisawa VE-12H-K** (SPDT; per K2
si usa solo il NO). I contatti devono essere verificati sul
datasheet in base alla tensione e al tipo di carico della valvola.

Dopo l'inizializzazione, a riposo entrambi i GPIO sono a 0: i relè sono
diseccitati e il motore è fermo. Durante reset e accensione non assumere
un livello basso garantito dai pad: verificare il circuito di pilotaggio
e misurare il comportamento prima che il firmware configuri le uscite.

## Microinterruttore ausiliario

Sulla serie 644 **non è un fine corsa**: chiude a un valore medio di apertura
dell'**80 %**. Il componente lo tratta di conseguenza:

| Manovra | Uso del micro |
|---|---|
| Apertura | la chiusura del micro è evidenza positiva di movimento; la corsa si completa dopo `aux_to_full_open_ms` |
| Chiusura | l'apertura del micro dice solo "sotto l'80 %"; la chiusura dura `travel_ms + close_margin_ms` (10 + 3 s). Se il micro resta chiuso oltre metà corsa si registra un avviso e la corsa prosegue a tempo, ordinaria o forzata; l'esito è `Unknown` se i contatti non concordano con il target |
| Al boot | stato sempre `Unknown`: nessuna coppia del micro certifica da sola il finecorsa |

I fine corsa veri sono interni all'attuatore e tolgono corrente al motore.
Il componente diseccita comunque i relè a fine manovra.

## Lettura dei due fotoaccoppiatori

`snapshot()` restituisce insieme posizione, stato feedback e anomalia.
La coppia viene filtrata per 400 ms: 0/1 = `open_side`, 1/0 = `not_open_side`,
0/0 = `both_active`, 1/1 = `neither_active`. Le ultime due sono anomalie quando
persistono; i transitori restano `settling`. Il recupero è filtrato allo stesso modo.

Con due ingressi configurati, se al termine della manovra manca una coppia valida
coerente con il target, la posizione resta `Unknown`. A riposo un feedback stabile
incompatibile invalida la stima precedente. Una chiusura forzata non viene interrotta
a metà da un feedback bloccato: completa il tempo, senza dichiarare una posizione
che i contatti non confermano. L’anomalia elettrica è separata dal fault motore.

Dettagli e diagnostiche MQTT: [feedback valvola](../../docs/valve_feedback.md).

## Macchina a stati

```
                  ┌──────────┐
                  │ Unknown  │◄──── boot, stop(), reset_fault(), feedback non confermato
                  └────┬─────┘
           request(Open)│  │request(Closed)
                  ┌─────▼──┐ └──────────┐
                  │Opening │            ▼
                  └───┬────┘      ┌──────────┐
       micro + corsa  │           │ Closing  │
                      ▼           └────┬─────┘
                  ┌────────┐           │ corsa completa
                  │  Open  │           ▼
                  └────────┘      ┌──────────┐
                                  │  Closed  │
      timeout della manovra       └──────────┘
      ─────────────────────────► ┌──────────┐
                                 │  Fault   │── reset_fault() ──► Unknown
                                 └──────────┘
      In Fault: OPEN rifiutato, CLOSE accettato (direzione sicura).
      Feedback incoerente a fine manovra o a riposo -> Unknown, non Fault.
```

Ogni manovra esegue una sequenza **break-before-make**:

1. `K2 = OFF`
2. attesa `settle_ms` (20 ms)
3. `K1 = direzione` (commutazione a vuoto)
4. attesa `settle_ms`
5. `K2 = ON`
6. polling ogni 20 ms fino a completamento / timeout / abort
7. `K2 = OFF`, attesa, `K1 = riposo` — **sempre**, qualunque sia l'esito

## Esercizio anti-grippaggio

`exercise()` accoda una chiusura parziale seguita dalla riapertura completa, per
evitare che la sfera si blocchi restando aperta per mesi. Accettato solo con
valvola `Open`, ferma, feedback a due ingressi stabile su `OpenSide` e nessun
lavoro in coda; altrimenti `ESP_ERR_INVALID_STATE`.

- **Chiusura parziale:** si ferma appena il micro e' stabile su `NotOpenSide`
  (sotto l'80 %) oppure dopo `exercise_close_max_ms` (default 5 s): la sfera
  non scende mai sotto meta' corsa e l'acqua non viene interrotta.
- **Esito** in `snapshot().exercise`: `Ok` se il micro ha commutato, `Seized` se
  no (anche `snapshot().seized = true`), `Aborted` se interrotto.
- **Riapertura:** manovra ordinaria `Open`, che completa la corsa con il micro.
- **Sicurezza:** `active_target_` resta `Open` e non forzato, quindi una chiusura
  forzata (allarme perdita) alza `abort_` e interrompe subito l'esercizio; un
  comando ordinario sostituisce un esercizio in coda o attende la fine di quello
  in corso.
- `seized` si azzera con un esercizio riuscito o con una manovra completa in cui
  il micro cambia lato.

La pianificazione (ogni N giorni, in un periodo di acqua ferma) sta in `main.cpp`.

## Uso da C++

```cpp
#include "valve_3point.hpp"

using namespace watercontrol;

ValveConfig cfg;
cfg.dir_gpio    = GPIO_NUM_5;   // K1 selettore
cfg.enable_gpio = GPIO_NUM_6;   // K2 enable
cfg.aux_gpio    = GPIO_NUM_7;   // U4, contatto apertura
cfg.aux_complement_gpio = GPIO_NUM_8; // U5, contatto complementare
cfg.travel_ms   = 10000;        // 644248

auto valve = ValveActuator::create(cfg);
if (!valve) { /* configurazione rifiutata, già loggata */ }

valve->set_state_callback([](ValveState s, void*) {
    ESP_LOGI("app", "valvola: %s", to_string(s));
}, nullptr);

valve->close();                 // non bloccante
valve->wait_idle(20000);        // opzionale

// Chiusura di emergenza: non fidarsi dello stato stimato
valve->close(/*force=*/true);
```

Il distruttore ferma il task e diseccita i relè. `valve` fuori scope = valvola
in sicurezza, senza codice di cleanup esplicito.

## Interfaccia disponibile

L'interfaccia implementata è C++, mostrata sopra. Non è presente nel progetto
un wrapper `valve_3point_c.h`; l'integrazione dei due ingressi usa `ValveConfig`.

## Note

- I comandi sono **non bloccanti**: accodano la manovra e ritornano.
  Usare `wait_idle()` per attendere.
- La callback gira nel task della valvola: **non bloccare**, accodare e uscire.
- `request()` su uno stato già raggiunto è un no-op, salvo `force = true`.
- In `Fault` i comandi sono rifiutati finché non si chiama `reset_fault()`,
  salvo `force = true`.
- `min_cycle_ms` impone una pausa fra manovre: il motore sincrono non va ciclato
  di continuo.
- L'attuatore **non ha ritorno a molla**: in mancanza di alimentazione la valvola
  resta dov'è. Per un sezionamento antiallagamento tenerla normalmente aperta.

## Stato di validazione

Aggiornamento del 10 settembre 2026: build completa ESP-IDF 6.1 per `esp32s3`
riuscita, con generazione di `build/WaterControl.bin` e controllo dimensioni OTA.
Superati i test host del doppio feedback, delle regressioni valvola e della
diagnostica MQTT, inclusa la validazione dei 27 payload discovery e del recupero esplicito Fault.

La suite generale include anche un test OTA preesistente che fallisce
sull'aspettativa `session_busy_` dopo un download senza riavvio automatico;
non è un test del doppio feedback e il codice OTA non è stato modificato qui.
Per ricompilare il firmware nell'ambiente ESP-IDF configurato:

```powershell
. C:\esp\v6.1\esp-idf\export.ps1
idf.py build
```

Non è stato eseguito flash né collaudo sulla valvola reale. Verificare al banco
polarità, filtraggio RC e condizioni di guasto prima dell'uso sull'impianto.
