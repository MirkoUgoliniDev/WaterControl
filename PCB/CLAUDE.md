# Regole di leggibilita degli schemi KiCad

## Posizionamento e accesso ai connettori PCB

Preferenza esplicita di Mirko, 2026-09-10: ingresso alimentazione a sinistra, I/O valvola
e contatore a destra; garantire l'accessibilita USB dell'ESP32.

- J1 sul bordo sinistro; J2/J5/J4/J3 allineati sul bordo destro, innesti verso l'esterno.
- U1 orizzontale in alto a sinistra, USB rivolta a sinistra quasi a filo bordo. Non mettere
  componenti davanti alla presa; conservare spazio per spina/cavo e apertura del contenitore.
- Stato corrente: 140 x 85 mm, `power-tidy-2026-09-10/summary.json`. Preservare layout e regole.
- PS1 TEL 8-2411WI 5 V / 1,6 A, origine (46,11;78,58), 90 gradi. D4 (22;73,5), C6 (32;71),
  C7 (40;71), ruotati -90 gradi; C9 (71,75;68). J1 (16;56,5), centro allineato a F2.
  Centri D4/C6/C7/PS1 allineati a y73,5; C8/C9 a x74,25. Conservare spazio sotto F2. Pin16 +Vin, 1 -Vin, 9 +Vout, 10 -Vout, 7/8 NC.
- H5 antenna NPTH 8,5 mm provvisorio a (76;86,5), area libera 14 mm, senza sovrapporsi ai condensatori.
- H6 passacavo NPTH 4 mm a (76;75,5), fuori dall'ingombro ESP32. Nessuna eccezione DRC H6/U1.
- WEEE sotto U2 a (95,31). U2 (109,18,5), 180 gradi; U3 (84,44), 90 gradi.
- Nessun piano di massa per il momento. Conservare keepout U1/U2/H5/PS1. H5 keepout centrato sul foro effettivo.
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
- Posizione attuale: centro (95, 31) mm, sotto il convertitore RS485 U2. In caso di riposizionamento mantenerlo visibile, leggibile e libero da componenti, pad e altri testi.
- E' sola grafica: senza pad e senza modello 3D, solo PCB, esclusa dalla distinta materiali e dai file di posizionamento; riferimento e valore nascosti.
- Conservarlo anche nelle rigenerazioni tramite `tools/add_weee_logo.py` (`ensure_weee_logo`), gia' richiamato dagli script di aggiornamento PCB. Non duplicarlo.
- Dopo modifiche verificarne la leggibilita nel render top ed eseguire i controlli ERC/DRC con parita previsti dal progetto.

## Quote PS1 verificate

TEL 8-2411WI: corpo nominale 23,8 x 13,7 x 8,0 mm, datasheet Traco 2024-08-07 p4.
Rapporto corrente delle quote: `ps1-dimensions-2026-09-10/summary.json`.
Conservare passo 2,54 mm, file 10,16 mm, fori 0,9 mm e courtyard maggiorato.
Modello PS1 aggiornato in `traco-3d-2026-09-11/`: corpo nominale con base, sei terminali,
raccordi superiori R2 mm approssimati e scritta TRACO. STEP/WRL locali
`WaterControl.3dshapes/TEL_8-2411WI.*`. Non e CAD ufficiale; non ripristinare il vecchio parallelepipedo.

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
