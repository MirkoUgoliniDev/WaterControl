"""Verifica che ogni footprint della scheda abbia un modello 3D REALMENTE presente sul disco.

Da lanciare con l'interprete di KiCad:
    "C:/Program Files/KiCad/10.0/bin/python.exe" tools/check_3d.py

La riga (model ...) dentro un .kicad_mod non garantisce che il file esista: diversi footprint
della libreria ufficiale dichiarano uno STEP che KiCad non distribuisce (relè G2RL, DC/DC Traco).
Questo script risolve le variabili di percorso e controlla l'esistenza del file.
Uscita: 0 se tutti i componenti hanno il 3D, 1 se qualcuno manca (fori di fissaggio esclusi).
"""
import os
import sys
import json
from pathlib import Path

import pcbnew

BOARD = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                     "WaterControl-PCB.kicad_pcb")
VARS = {
    "KIPRJMOD": str(Path(BOARD).parent).replace("\\", "/"),
    "KICAD10_3DMODEL_DIR": "C:/Program Files/KiCad/10.0/share/kicad/3dmodels",
    "CUSTOM_COMPONENTS": "C:/Lavori/PCB/KiCad-CustomComponents",
}
VARS.update(json.loads(Path(BOARD).with_suffix('.kicad_pro').read_text()).get('text_variables', {}))
# Riferimenti che non sono componenti fisici: nessun 3D atteso.
IGNORA = ("H",)


def risolvi(path):
    for k, v in VARS.items():
        path = path.replace("${%s}" % k, v).replace("$(%s)" % k, v)
    return path


def main():
    board = pcbnew.LoadBoard(BOARD)
    ok, mancanti, senza = [], [], []
    for fp in sorted(board.GetFootprints(), key=lambda f: f.GetReference()):
        ref = fp.GetReference()
        if ref.startswith(IGNORA):
            continue
        # Loghi e grafica solo PCB, privi di pad: serigrafia, non componenti fisici.
        if fp.GetAttributes() & pcbnew.FP_BOARD_ONLY and not list(fp.Pads()):
            continue
        modelli = list(fp.Models())
        if not modelli:
            senza.append((ref, fp.GetFPIDAsString()))
            continue
        for m in modelli:
            f = risolvi(m.m_Filename)
            base, _ = os.path.splitext(f)
            # KiCad accetta .step/.stp/.wrl: basta che una variante esista
            trovato = next((e for e in (".step", ".stp", ".STEP", ".wrl", ".wrz")
                            if os.path.isfile(base + e)), None)
            if trovato:
                ok.append(ref)
            else:
                mancanti.append((ref, fp.GetFPIDAsString(), m.m_Filename))

    print("Footprint con 3D presente: %d" % len(ok))
    if senza:
        print("\nSENZA modello dichiarato (%d):" % len(senza))
        for ref, fpid in senza:
            print("  %-5s %s" % (ref, fpid))
    if mancanti:
        print("\nMODELLO DICHIARATO MA FILE ASSENTE (%d):" % len(mancanti))
        for ref, fpid, path in mancanti:
            print("  %-5s %s\n        -> %s" % (ref, fpid, path))
    if not senza and not mancanti:
        print("\nTutti i componenti hanno il modello 3D.")
    return 1 if (senza or mancanti) else 0


if __name__ == "__main__":
    sys.exit(main())
