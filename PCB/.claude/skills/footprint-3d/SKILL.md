---
name: footprint-3d
description: Scegliere un footprint KiCad che abbia il modello 3D (STEP) e verificarlo; regola fissa del progetto WaterControl-PCB. Usare quando si assegna o cambia un footprint, o quando l'utente chiede "3D", "STEP", "si vede nel render".
---

# Footprint con modello 3D

Regola dell'utente (2026-09-08): ogni componente deve avere un footprint con modello 3D; **se per un
componente non e' possibile, va segnalato esplicitamente nella risposta**, non lasciato passare.

La riga `(model ...)` dentro un `.kicad_mod` non basta: diversi footprint ufficiali dichiarano uno STEP
che KiCad non distribuisce. Il controllo vero e' l'esistenza del file.

## Procedura
1. Candidati: `ls "C:/Program Files/KiCad/10.0/share/kicad/footprints/<Lib>.pretty" | grep -i <chiave>`.
2. Modelli disponibili: `ls "C:/Program Files/KiCad/10.0/share/kicad/3dmodels/<Lib>.3dshapes" | grep -i <chiave>`.
   Tenere solo i footprint presenti in entrambe le liste: la riga `(model ...)` nel `.kicad_mod` non
   basta, il file STEP può mancare.
3. Confrontare passo e dimensioni col datasheet in `../Firmware/docs/<componente>` e col footprint
   precedente (`(pad ...)`, `(descr ...)`); dopo la sostituzione controllare gli ingombri (`courtyards_overlap`).
4. Se nessun candidato ha il 3D: dirlo, proporre l'alternativa più vicina e chiedere; annotare l'eccezione
   nel README (sezione "Regole di progetto").
5. Verifica finale: `"C:/Program Files/KiCad/10.0/bin/python.exe" tools/check_3d.py` (elenca i modelli
   dichiarati ma assenti) piu' `pcb render` e sguardo al PNG; il componente deve comparire in 3D.
   In alternativa `kicad-cli pcb export step -o out.step` e leggere le righe "File not found".
6. Riferire sempre la situazione: quanti componenti hanno il 3D e quali no, con il motivo.

## Scelte già fatte
- Fusibili 5x20 (F1, F2): `Fuse:Fuseholder_Cylinder-5x20mm_Schurter_0031_8201_Horizontal_Open`
  (2 pin più foro di fissaggio, ingombro 26 x 10 mm, origine sul pin 1).
- K1/K2 (footprint G2RL): KiCad dichiara lo STEP ma non lo distribuisce. Risolti il 2026-09-08 puntando
  al modello orfano `Relay_THT.3dshapes/Relay_DPDT_Omron_G2RL.step` con `(rotate (xyz 0 0 90))`:
  il bbox del modello (28,8 x 12,5 x 19,2 mm) combacia col contorno F.Fab del footprint ruotato.
  Attenzione al segno: con -90 il corpo finisce fuori dal bordo scheda.
- PS1 (storico, Traco TDN 5-2411WI, sostituito dal TEL 8-2411WI: modello in `CustomComponents/TRACO -TEL 8-2411WI`): nessun modello esistente, ne' in KiCad ne' dal costruttore. Usato un
  segnaposto generato con `tools/make_box_step.py` (13,2 x 9,1 x 10,2 mm dal datasheet) in
  `CustomComponents/TRACO-TDN5WI/`. Alternative con 3D vero valutate e scartate: Traco TEN 10
  (50,8 x 25,4 mm) e XP Power ITX1205SA (ingresso solo 9-18 V).
- Stato al 2026-09-08: 37 componenti su 37 con 3D, export STEP pulito. I fori H1..H4 non contano.

## Quando un modello non esiste proprio
1. Prendere le quote del case dal datasheet del costruttore.
2. `python tools/make_box_step.py OUT.step NOME X0 Y0 Z0 X1 Y1 Z1` (coordinate del modello 3D: X come il
   footprint, **Y invertita**, Z da 0 verso l'alto). Salvare sotto `CustomComponents/<parte>/`.
3. Puntare il footprint al file con `${CUSTOM_COMPONENTS}/...` e verificare con `tools/check_3d.py`
   piu' `kicad-cli pcb export step`.
4. **Dire all'utente che e' un segnaposto**, non il modello del costruttore.
- Connettori estraibili (scelti dall'utente): passo 3,5 mm →
  `Connector_Phoenix_MC:PhoenixContact_MC_1,5_N-G-3.5_1x0N_P3.50mm_Horizontal` (N = 2..5, usati per J2..J5);
  passo 5 mm → `Connector_Phoenix_MSTB:PhoenixContact_MSTB_2,5_N-GF_1x0N_P5.00mm_Horizontal_ThreadedFlange`.
  Entrambi con STEP. J1 (12 V in) resta Phoenix MKDS 1,5 a vite. Ingombro MC 3,5: ~11 mm di profondità,
  larghezza 3,5·N + 6 mm, origine sul pin 1: tenerli a ≥ 1 mm dal bordo.
