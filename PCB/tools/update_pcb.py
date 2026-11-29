# -*- coding: utf-8 -*-
"""Aggiorna WaterControl-PCB.kicad_pcb dalla netlist: nuovi footprint (Control + fori), reti, contorno."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pcbnew
from netparse import load
from add_weee_logo import ensure_weee_logo
from place_io_edges import PLACE as EDGE_IO_PLACE

PCB = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "WaterControl-PCB.kicad_pcb")
NET = os.path.join(os.path.dirname(os.path.abspath(__file__)), "net.net")
FPDIR = r"C:/Program Files/KiCad/10.0/share/kicad/footprints"
CUSTOM = r"C:/Lavori/PCB/KiCad-CustomComponents"

comps, nets = load(NET)
board = pcbnew.LoadBoard(PCB)
FP_IO = pcbnew.PCB_IO_KICAD_SEXPR()
mm = pcbnew.VECTOR2I_MM

# --- contorno: 160x90 -> 220x90 (sezione valvola a destra) ---
for d in board.GetDrawings():
    if d.GetLayer() == pcbnew.Edge_Cuts and d.GetShape() == pcbnew.SHAPE_T_RECT:
        d.SetStart(mm(10, 10)); d.SetEnd(mm(230, 100)); print("contorno ->", d.GetStart(), d.GetEnd())

# --- posizioni dei nuovi footprint (mm, rotazione gradi) ---
PLACE = {
    "U3":  (177.0, 22.0, 0),
    "C1":  (177.0, 46.0, 0),
    "C2":  (187.0, 46.0, 0),
    "K1":  (193.0, 16.0, 0),
    "K2":  (208.0, 16.0, 0),
    "F1":  (177.0, 82.0, 0),
    "RV1": (194.0, 72.0, 0),
    "RV2": (211.0, 72.0, 0),
    "J3":  (190.0, 90.5, 0),
    "J4":  (204.0, 90.5, 0),
    "J5":  (220.5, 58.0, 90),
    "U4":  (172.0, 56.0, 180),
    "U5":  (172.0, 66.0, 180),
    "R1":  (176.0, 52.0, 0),
    "D1":  (178.0, 57.0, 0),
    "R3":  (176.0, 62.0, 0),
    "D2":  (178.0, 67.0, 0),
    "R2":  (148.0, 52.0, 0),
    "C3":  (148.0, 58.0, 0),
    "R4":  (148.0, 64.0, 0),
    "C4":  (148.0, 70.0, 0),
    "J1":  (24.0, 93.0, 0),
    "F2":  (34.5, 91.0, 0),
    "D4":  (70.0, 84.0, 0),
    "C6":  (66.0, 92.0, 0),
    "C7":  (77.0, 97.0, 0),
    "PS1": (80.0, 84.0, 0),
    "C8":  (92.0, 93.0, 0),
    "C9":  (99.0, 91.0, 0),
    "J2":  (140.0, 80.0, 0),
    "D3":  (72.0, 20.0, 0),
    "R5":  (72.0, 37.0, 90),
    "R6":  (90.0, 32.0, 90),
    "SW1": (80.0, 44.0, 0),
    "C5":  (92.0, 48.0, 90),
    "H1":  (16.0, 16.0, 0),
    "H2":  (224.0, 16.0, 0),
    "H3":  (16.0, 94.0, 0),
    "H4":  (224.0, 94.0, 0),
}

# Keep user-requested connector edges when recreating a footprint.
PLACE.update(EDGE_IO_PLACE)
existing = {fp.GetReference(): fp for fp in board.GetFootprints()}
# 1) impronte da ricreare (cambiate rispetto alla netlist) e da aggiungere
changed = [ref for ref, fp in existing.items() if ref in comps and fp.GetFPIDAsString() != comps[ref]["footprint"]]
todo = [ref for ref in sorted(comps) if ref not in existing or ref in changed]
# 2) caricare TUTTE le impronte prima di toccare la scheda (board.Remove rompe i wrapper SWIG successivi)
loaded = {}
for ref in todo:
    c = comps[ref]
    lib, name = c["footprint"].split(":")
    libpath = os.path.join(FPDIR, lib + ".pretty")
    if not os.path.isdir(libpath):
        for d in os.listdir(CUSTOM):
            cand = os.path.join(CUSTOM, d, lib + ".pretty")
            if os.path.isdir(cand): libpath = cand
    fp = FP_IO.FootprintLoad(libpath, name)
    if fp is None: raise SystemExit("footprint non trovato: " + c["footprint"])
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    fp.SetReference(ref); fp.SetValue(c["value"])
    x, y, rot = PLACE[ref]
    fp.SetPosition(mm(x, y)); fp.SetOrientationDegrees(rot)
    fp.SetPath(pcbnew.KIID_PATH(c["sheettst"].rstrip("/") + "/" + c["tstamp"]))
    try:
        fp.SetSheetname(c["sheetpath"].strip("/")); fp.SetSheetfile(c["sheetpath"].strip("/") + ".kicad_sch")
    except Exception as e: print("sheetname:", e)
    loaded[ref] = fp
# 3) rimuovere le vecchie e aggiungere le nuove
for ref in changed:
    print("impronta cambiata, ricreo:", ref, existing[ref].GetFPIDAsString(), "->", comps[ref]["footprint"])
    board.Remove(existing[ref])
added = []
for ref in todo:
    board.Add(loaded[ref]); added.append(ref)
print("aggiunti:", added)

# --- campi simbolo -> impronta (Manufacturer, MPN, Note, ...) per la parita' schema/PCB ---
for fp in board.GetFootprints():
    c = comps.get(fp.GetReference())
    if not c: continue
    for k, v in c["fields"].items():
        if k in ("Reference", "Value", "Footprint", "Description"): continue
        fp.SetField(k, v)
    for f in fp.GetFields():
        if f.GetName() not in ("Reference", "Value"): f.SetVisible(False)

# --- reti: sincronizzazione completa pad <- netlist ---
padnet = {}
for name, nodes in nets.items():
    for ref, pin in nodes: padnet[(ref, pin)] = name
def getnet(name):
    ni = board.FindNet(name)
    if ni is None or ni.GetNetCode() <= 0 and name != "":
        ni = pcbnew.NETINFO_ITEM(board, name); board.Add(ni)
    return ni
changed = 0
for fp in board.GetFootprints():
    for pad in fp.Pads():
        want = padnet.get((fp.GetReference(), pad.GetNumber()))
        if want is None:
            if pad.GetNetname(): pad.SetNetCode(0); changed += 1
            continue
        if pad.GetNetname() != want:
            pad.SetNet(getnet(want)); changed += 1
print("pad aggiornati:", changed)
try:
    board.RemoveUnusedNets(None)
except Exception as e:
    print("RemoveUnusedNets:", e)

# --- serigrafia: avviso sezione valvola ---
t = pcbnew.PCB_TEXT(board)
t.SetText("SEZIONE VALVOLA 24VAC"); t.SetPosition(mm(205, 47))
t2 = pcbnew.PCB_TEXT(board); t2.SetText("12V IN / GNDPWR - isolato"); t2.SetPosition(mm(45, 84)); t2.SetLayer(pcbnew.F_SilkS); t2.SetTextSize(mm(1.2, 1.2)); board.Add(t2); t.SetLayer(pcbnew.F_SilkS)
t.SetTextSize(mm(1.2, 1.2)); board.Add(t)

ensure_weee_logo(board)
board.Save(PCB)
print("salvato", PCB)

# --- verifica pad vs netlist ---
board = pcbnew.LoadBoard(PCB)
FP_IO = pcbnew.PCB_IO_KICAD_SEXPR()
bad = 0; tot = 0
seen = set()
for fp in board.GetFootprints():
    for pad in fp.Pads():
        tot += 1
        key = (fp.GetReference(), pad.GetNumber()); seen.add(key)
        want = padnet.get(key, "")
        if pad.GetNetname() != want:
            bad += 1; print("MISMATCH", key, pad.GetNetname(), "!=", want)
missing = [k for k in padnet if k not in seen]
print("pad verificati %d, mismatch %d, nodi netlist senza pad: %s" % (tot, bad, missing))
