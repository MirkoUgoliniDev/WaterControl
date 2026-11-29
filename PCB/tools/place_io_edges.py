"""Apply the 2026-09-10 edge connector layout to the unrouted board.

Run with KiCad's Python from the project directory. The immutable before copy
allows repeatable placement iterations; refuse to replace a routed board.
"""
from pathlib import Path
import json
import pcbnew as p

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'placement-io-2026-09-10'
PCB = ROOT / 'WaterControl-PCB.kicad_pcb'
BASE = OUT / 'before' / PCB.name

PLACE = {
    'U1': (69, 26, -90),  # USB mouth x=10.31, facing the left edge x=10.
    'J1': (16, 69, -90),
    'F2': (30, 69, 0), 'D4': (64, 61, 0), 'C6': (64, 74, 0),
    'C7': (76, 71, 90), 'PS1': (83, 68, 0),
    'C8': (96, 69, 0), 'C9': (98, 79, 0),
    'SW1': (42, 56, 0), 'R6': (66, 56, 0), 'C5': (83, 56, 0),
    'U2': (125, 40, 180),
    'J2': (221, 43, 90), 'J5': (221, 59, 90),
    'J4': (221, 74, 90), 'J3': (221, 86.5, 90),
    'U3': (165, 22, 0), 'C1': (165, 46, 0), 'C2': (157, 46, 0),
    'K1': (181, 16, 0), 'K2': (198, 16, 0),
    'RV1': (195, 62, 0), 'RV2': (195, 76, 0), 'F1': (182, 90, 0),
}

def padnets(board):
    return sorted((f.GetReference(), pad.GetNumber(), pad.GetNetname(),
                   pad.m_Uuid.AsString()) for f in board.GetFootprints()
                  for pad in f.Pads())

def apply_layout(board):
    fps = {f.GetReference(): f for f in board.GetFootprints()}
    for ref, (x, y, angle) in PLACE.items():
        f = fps[ref]
        f.SetOrientationDegrees(angle)
        f.SetPosition(p.VECTOR2I_MM(x, y))
        # References are readable from the normal top view; values stay on Fab.
        f.Reference().SetTextAngle(p.EDA_ANGLE(0, p.DEGREES_T))
        f.Value().SetVisible(False)
        box = f.GetBoundingBox(False, False)
        f.Reference().SetPosition(p.VECTOR2I(
            box.GetCenter().x, box.GetTop() - p.FromMM(1.1)))
    for d in board.GetDrawings():
        if not isinstance(d, p.PCB_TEXT):
            continue
        if d.GetText() == '12V IN / GNDPWR - isolato':
            d.SetText('12V IN')
            d.SetTextAngle(p.EDA_ANGLE(0, p.DEGREES_T))
            d.SetPosition(p.VECTOR2I_MM(18, 82))
        elif d.GetText() == 'SEZIONE VALVOLA 24VAC':
            d.SetText('VALVOLA 24VAC')
            d.SetPosition(p.VECTOR2I_MM(199, 48))
    labels = [
        ('USB ESP32', 20, 22, 0),
        ('CONTATORE', 213, 36, 90),
        ('FEEDBACK', 213, 55, 90),
        ('VALVOLA', 213, 70, 90),
        ('24VAC IN', 213, 84, 90),
    ]
    for text, x, y, angle in labels:
        t = p.PCB_TEXT(board)
        t.SetText(text)
        t.SetPosition(p.VECTOR2I_MM(x, y))
        t.SetLayer(p.F_SilkS)
        t.SetTextSize(p.VECTOR2I_MM(1, 1))
        t.SetTextThickness(p.FromMM(.15))
        t.SetTextAngle(p.EDA_ANGLE(angle, p.DEGREES_T))
        board.Add(t)
    return board

if __name__ == '__main__':
    current = p.LoadBoard(str(PCB))
    assert not list(current.GetTracks()), 'Board has routing; do not reset placement'
    board = p.LoadBoard(str(BASE))
    before = padnets(board)
    assert padnets(current) == before, 'Board connectivity changed since backup'
    apply_layout(board)
    assert padnets(board) == before
    p.SaveBoard(str(PCB), board)
    after = p.LoadBoard(str(PCB))
    assert padnets(after) == before
    (OUT / 'placement.json').write_text(json.dumps(PLACE, indent=2))
    print(f'Placed {len(PLACE)} footprints; {len(before)} pad identities and nets unchanged.')
