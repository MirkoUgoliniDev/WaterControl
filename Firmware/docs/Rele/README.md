# Relè della valvola

Controller: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**.
GPIO5/P1.5 comanda K1, GPIO6/P1.6 comanda K2, tramite i fotoaccoppiatori PC817 U6/U7
e l'ULN2003A (U3). I GPIO sono a logica 3,3 V; le bobine usano il **+12 V d'ingresso**.
Mappa completa: [hardware.md](../hardware.md).

## Configurazione

La valvola a 3 punti è comandata con due relè PCB, entrambi con **bobina a
12 V DC** (400 Ω, circa 30 mA):

| Relè | Tipo | Funzione | Modello montato |
| --- | --- | --- | --- |
| K1 | SPDT/1CO | Selezione `APRI` / `CHIUDI` | Fujitsu/Takamisawa VE-12H-K |
| K2 | SPDT usato come SPST-NO | Abilitazione alimentazione motore | Fujitsu/Takamisawa VE-12H-K |

Contatti VE-12H-K: 5 A NO / 3 A NC a 250 V AC. La serie VE è fuori produzione dal 2020.
Componente KiCad: `KiCadGen:VE12H-K`. La bobina a 12 V DC non determina la tensione del carico. I contatti possono
commutare una valvola a 24 V AC/DC oppure, se il datasheet e il progetto PCB lo
consentono, un carico a 220/230 V AC.

## Pilotaggio

Le due bobine sono pilotate da un ULN2003A che sta sul **lato 12 V** (`+12V` / `GNDPWR`).
I GPIO lo comandano attraverso due PC817, così il lato logica resta isolato:

```text
GPIO5 -- R7 680 -- LED PC817 U6 -- GND          (lato logica, circa 3 mA)
GPIO6 -- R8 680 -- LED PC817 U7 -- GND
+12V -- transistor U6 -- IN1 ULN2003A (K1_DRV)  (lato 12 V)
+12V -- transistor U7 -- IN2 ULN2003A (K2_DRV)

+12V -------- bobina K1 -------- OUT1 ULN2003A
+12V -------- bobina K2 -------- OUT2 ULN2003A
GND ULN2003A - GNDPWR
COM ULN2003A - +12V
```

Il pin `COM` usa i diodi interni dell'ULN2003A per lo smorzamento delle
bobine. C10 da 100 nF/50 V disaccoppia U3 sul +12 V; C6 da 220 uF/50 V
all'ingresso fa da riserva. GPIO alto = relè eccitato, come prima.

## Contatti di potenza

```text
Alimentazione valvola -- fusibile -- K2 COM
K2 NO ---------------------------- K1 COM
K1 NC ---------------------------- ingresso CHIUDI
K1 NO ---------------------------- ingresso APRI
Comune alimentazione ------------- comune valvola
```

K2 deve essere disattivato prima di cambiare direzione con K1. Il firmware deve
lasciare un breve intervallo tra la diseccitazione di K2, la commutazione di K1
e la riattivazione di K2.

## Protezioni e tensioni

- Usare un fusibile separato sul circuito della valvola.
- Per carichi motore valutare RC snubber o varistore appropriato alla tensione
  del carico.
- Verificare il rating del relè per carichi induttivi: il valore in ampere per
  carichi resistivi non è sufficiente.
- Per 220/230 V AC usare separazione fisica, distanze di isolamento adeguate,
  morsetti certificati e un contenitore idoneo. Non portare la rete vicino alle
  piste dell'ESP32 o del 5 V.
- La realizzazione e il collaudo del circuito a tensione di rete devono essere
  eseguiti da personale qualificato.

Le descrizioni dei contatti sono disponibili nelle sottocartelle `SPDT/` e
`SPST-NO/`; il datasheet del relè montato è `VE12H-K/datasheet.pdf`
(`G5RL.pdf` resta come riferimento del relè usato in precedenza). I PDF sono copie locali non versionate:
i link alle fonti originali sono in [`Docs/docLinks`](../../../Docs/docLinks/README.md).