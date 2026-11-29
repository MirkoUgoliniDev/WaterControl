# Relè della valvola

Controller: **Waveshare ESP32-S3-DEV-KIT-N16R8-U**.
GPIO5/P1.5 pilota IN1 dell'ULN2003A (K1), GPIO6/P1.6 pilota IN2 (K2).
I GPIO sono a logica 3,3 V; le bobine usano il rail 5 V della scheda portante.
Mappa completa: [hardware.md](../hardware.md).

## Configurazione

La valvola a 3 punti è comandata con due relè PCB, entrambi con **bobina a
5 V DC**:

| Relè | Tipo | Funzione | Modello documentato |
| --- | --- | --- | --- |
| K1 | SPDT/1CO | Selezione `APRI` / `CHIUDI` | Omron G5RL-1-E-HR-5VDC |
| K2 | SPST-NO | Abilitazione alimentazione motore | Omron G5RL-1A-E-HR-5VDC |

La bobina a 5 V DC non determina la tensione del carico. I contatti possono
commutare una valvola a 24 V AC/DC oppure, se il datasheet e il progetto PCB lo
consentono, un carico a 220/230 V AC.

## Pilotaggio

Le due bobine sono pilotate da un ULN2003A:

```text
+5 V -------- bobina K1 -------- OUT1 ULN2003A
+5 V -------- bobina K2 -------- OUT2 ULN2003A

GPIO5 ------ IN1 ULN2003A (K1)
GPIO6 ------ IN2 ULN2003A (K2)
GND ESP32 -- GND ULN2003A
COM ULN2003A - +5 V
```

Il pin `COM` usa i diodi interni dell'ULN2003A per lo smorzamento delle
bobine. Aggiungere almeno un condensatore da 100 nF vicino all'integrato e un
condensatore elettrolitico da 47-220 uF sulla linea 5 V.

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
`SPST-NO/`; il datasheet del relè è `G5RL.pdf`.