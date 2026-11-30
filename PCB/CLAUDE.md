# Regole di leggibilita degli schemi KiCad

## Posizionamento e accesso ai connettori PCB

Preferenza esplicita di Mirko, 2026-09-10: ingresso alimentazione a sinistra, I/O valvola
e contatore a destra; garantire l'accessibilita USB dell'ESP32.

- J1 sul bordo sinistro; J2/J5/J4/J3 allineati sul bordo destro, innesti verso l'esterno.
- U1 orizzontale in alto a sinistra, USB rivolta a sinistra quasi a filo bordo. Non mettere
  componenti davanti alla presa; conservare spazio per spina/cavo e apertura del contenitore.
- Stato corrente: 140 x 85 mm, `power-tidy-2026-09-10/summary.json`. Preservare layout e regole.
- PS1 TEL 8-2411WI 5 V / 1,6 A, impronta `KiCadGen:TEL_87-2411WI` (dal 2026-11-29, stessi pad), pad 1 in (46,11;78,58). D4 (22;73,5), C6 (32;71),
  C7 (40;71), ruotati -90 gradi; C9 (71,75;68). J1 (16;56,5), centro allineato a F2.
  Centri D4/C6/C7/PS1 allineati a y73,5; C8/C9 a x74,25. Conservare spazio sotto F2. Pin16 +Vin, 1 -Vin, 9 +Vout, 10 -Vout, 7/8 NC.
- H5 antenna NPTH 8,5 mm provvisorio a (76;86,5), area libera 14 mm, senza sovrapporsi ai condensatori.
- H6 passacavo del cavo d'antenna, NPTH 4 mm. Preferenza esplicita di Mirko, 2026-11-30: va messo **vicino al
  connettore d'antenna (U.FL) del WROOM-1U**, subito a destra del bordo della devkit U1, a (77,6;41).
  Fuori dall'ingombro di U1, nessuna eccezione DRC H6/U1. Non riportarlo vicino al foro antenna H5.
  Le piste del fascio a destra di U1 (GND, GNDPWR, +12V, FB_APERTA) girano attorno al foro.
- WEEE a (78,16). U2 (109,18,5), 180 gradi.
- Blocco relè (2026-11-29): U6/U7 PC817 a (96,2;35,35)/(96,2;41), R7/R8 a (84;35,35)/(84;41) passo 7,62,
  U3 ULN2003A a (108,7;40,54) 0 gradi sul lato 12 V, C10 a (115,7;61,5), K1/K2 VE12H-K a (127,88;40,5)/(127,88;57,5).
  Courtyard di U3, K1/K2 e morsetti J a contatto: non avvicinare. Isolamento 2 mm fra domini dal `.kicad_dru`.
- Piani di massa dal 2026-11-29 (richiesti da Mirko): `GND` lato logica e `GNDPWR` ingresso 12 V, su F.Cu e B.Cu, separati 2 mm.
  Nessun piano su lato valvola e lato RS485 isolato, sotto i fotoaccoppiatori, a meno di 2 mm dai fori H1..H4.
  Area regola `Bus12V_no_GND_pour_on_top` (F.Cu) sopra il bus 12 V che corre su B.Cu. Teardrop su pad passanti e via.
  Angoli scheda R 3 mm. Dopo modifiche alle piste: riempire le zone e rifare il DRC (`kicad-cli pcb drc --refill-zones --save-board`).
- Serigrafia: solo sigle da 0,9 mm, valori nascosti (restano su F.Fab).
- Conservare keepout U1/U2/H5/PS1. H5 keepout centrato sul foro effettivo.
- Segnali 0,40 mm, curve libere a 45 gradi. GND, GNDPWR, PE e lato valvola separati.
- ERC, DRC, parita, non connessi ed esclusioni DRC a zero.
- L'utente autorizza API/script senza mouse per completare rapidamente il lavoro.
- Fare backup prima delle modifiche. Non rieseguire vecchi script di preparazione/importazione:
  sovrascriverebbero questa revisione. PS1 ha un modello dimensionale e U1 un modello adattato.

## Schemi

Preferenza esplicita di Mirko, 2026-09-08: componenti e testi devono essere ben distanziati e leggibili.

- Usare lo spazio libero del foglio: evitare sovrapposizioni fra componenti, riferimenti, valori, nomi dei pin, fili ed etichette.
- Per condensatori affiancati partire indicativamente da 20-25 mm fra i centri e aumentare lo spazio se i valori sono lunghi. Questa indicazione riguarda lo schema, non il posizionamento sul PCB.
- Tenere riferimenti e valori orizzontali, separati dal corpo del componente e dai simboli di alimentazione. Controllare l'orientamento effettivo dei testi sui componenti ruotati.
- Allargare i simboli quando le colonne dei nomi dei pin sono troppo vicine. Separare chiaramente i gruppi funzionali.
- Impaginare le note andando a capo; non invadere il cartiglio o i bordi del foglio.
- Aggiornare lo schema del progetto effettivamente usato, oltre alla libreria quando necessario. Le rigenerazioni non devono ripristinare disposizioni compresse o sovrapposte.
- Conservare un backup prima delle modifiche. Dopo gli spostamenti verificare che la netlist sia invariata e controllare visivamente il foglio renderizzato prima di dichiarare concluso il lavoro.

## Simbolo di smaltimento sul PCB

Preferenza esplicita di Mirko, 2026-09-10: mantenere il bidone barrato WEEE sulla serigrafia del PCB.

- Usare il footprint ufficiale `Symbol:WEEE-Logo_5.6x8mm_SilkScreen`, riferimento `LOGO1`, su `F.SilkS`.
- Posizione attuale: centro (78, 16) mm (spostato il 2026-11-29 per far posto a U6/R7). In caso di riposizionamento mantenerlo visibile, leggibile e libero da componenti, pad e altri testi.
- E' sola grafica: senza pad e senza modello 3D, solo PCB, esclusa dalla distinta materiali e dai file di posizionamento; riferimento e valore nascosti.
- Conservarlo anche nelle rigenerazioni tramite `tools/add_weee_logo.py` (`ensure_weee_logo`), gia' richiamato dagli script di aggiornamento PCB. Non duplicarlo.
- Dopo modifiche verificarne la leggibilita nel render top ed eseguire i controlli ERC/DRC con parita previsti dal progetto.

## Quote PS1 verificate

TEL 8-2411WI: corpo nominale 23,8 x 13,7 x 8,0 mm, datasheet Traco 2024-08-07 p4.
Rapporto corrente delle quote: `ps1-dimensions-2026-09-10/summary.json`.
Conservare passo 2,54 mm, file 10,16 mm, fori 0,9 mm e courtyard maggiorato.
Dal 2026-11-29 l'impronta e' `KiCadGen:TEL_87-2411WI`: stessi pad, ma fori 0,75 mm stimati dal generatore (da verificare).
Modello PS1 aggiornato in `traco-3d-2026-09-11/`: corpo nominale con base, sei terminali,
raccordi superiori R2 mm approssimati e scritta TRACO. STEP/WRL locali
`WaterControl.3dshapes/TEL_8-2411WI.*` (cancellati il 2026-11-29: PS1 usa `libraries/KiCadGen.3dshapes/TEL_87-2411WI.*`).

## Librerie di progetto

Tutte in `PCB/libraries/`: `KiCadGen.kicad_sym`, `KiCadGen.pretty`, `KiCadGen.3dshapes`, `WaterControl.pretty`.
Tabelle e modelli 3D usano `${KIPRJMOD}/libraries/...`. KiCadGen "Installa nel progetto" scrive nella radice di `PCB/`:
dopo un'installazione spostare i file in `libraries/` e correggere tabelle e percorsi `(model ...)`.

## Produzione

File per JLCPCB (solo PCB) in `fabrication/jlcpcb/`, da rigenerare dopo ogni modifica al PCB.
U1: fori 1,0 mm e pad 1,5 mm modificati a mano rispetto a KiCadGen (0,5 mm): non sovrascrivere l'impronta
`libraries/KiCadGen.pretty/ESP32-S3-DEVKIT-NXRX.kicad_mod` senza rifare la modifica. PS1: fori 0,75 mm confermati da Mirko.
PS1: nessun rame su F.Cu sotto il corpo (datasheet Traco); area regola `PS1_no_copper_on_top_under_converter`, non rimuoverla.

## Relè K1/K2

Dal 2026-11-29 K1/K2 sono `KiCadGen:VE12H-K` (Fujitsu/Takamisawa VE-12H-K, bobina 12 V DC 400 ohm).
Bobine e U3 ULN2003A sul lato `+12V`/`GNDPWR`; i GPIO5/6 comandano U3 tramite PC817 U6/U7 (R7/R8 680 ohm).
Non collegare U3 o le bobine a `+5V`/`GND`: romperebbe l'isolamento di PS1.

## Modello U2 RS485

Dal 2026-11-29 U2 usa `KiCadGen:RS485` (simbolo, impronta forata e STEP della libreria di progetto
`KiCadGen`); il keepout sotto il modulo e' la zona di scheda `RS485_U2_no_copper_under_module`.
Storico (non piu' usato sul PCB): modello STEP/WRL dettagliato da foto nella libreria CustomComponents originale.
Ingombro 42,8 x 15,2 x 4,75 mm; dettagli interni visivi approssimati.
Sorgente progetto `tools/make_rs485_model.py`, helper `tools/cad_model_export.py`.
Sorgente libreria `script/build_3dmodel.py`, helper `script/cad_model_export.py`.
Non ripristinare il vecchio blocco di inviluppo. Stato: `rs485-3d-2026-09-11/installation.json`.

Generatori 3D nelle cartelle dei componenti: `Waveshare-TTL-To-RS485/script/`
e `TRACO -TEL 8-2411WI/script/`. Istruzioni in ciascun `script/README.txt`.
