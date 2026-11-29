"""Aggiunge il bidone barrato WEEE alla serigrafia, senza componenti elettrici."""
from pathlib import Path

import pcbnew

ROOT = Path(__file__).resolve().parents[1]
NAME = "WEEE-Logo_5.6x8mm_SilkScreen"
LIBRARY = "C:/Program Files/KiCad/10.0/share/kicad/footprints/Symbol.pretty"


def ensure_weee_logo(board):
    """Conserva posizione/orientamento di un logo esistente nelle rigenerazioni."""
    for footprint in board.GetFootprints():
        if footprint.GetFPIDAsString() == "Symbol:" + NAME:
            return footprint
    if any(fp.GetReference() == "LOGO1" for fp in board.GetFootprints()):
        raise ValueError("Il riferimento LOGO1 e' gia' occupato")
    fp_io = pcbnew.PCB_IO_KICAD_SEXPR()
    logo = fp_io.FootprintLoad(LIBRARY, NAME)
    if logo is None:
        raise FileNotFoundError(NAME)
    logo.SetFPID(pcbnew.LIB_ID("Symbol", NAME))
    logo.SetReference("LOGO1")
    logo.SetValue(NAME)
    logo.SetPosition(pcbnew.VECTOR2I_MM(164, 91))
    logo.SetAttributes(logo.GetAttributes() | pcbnew.FP_BOARD_ONLY
                       | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES)
    for field in logo.GetFields():
        field.SetVisible(False)
    board.Add(logo)
    return logo


if __name__ == "__main__":
    path = ROOT / "WaterControl-PCB.kicad_pcb"
    board = pcbnew.LoadBoard(str(path))
    logo = ensure_weee_logo(board)
    board.Save(str(path))
    print("WEEE su F.SilkS, 5.6 x 8 mm, centro:",
          pcbnew.ToMM(logo.GetPosition().x), pcbnew.ToMM(logo.GetPosition().y))
