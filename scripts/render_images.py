"""Rigenera le immagini della documentazione (Docs/images) dal PCB e dallo schema correnti.

Uso, dalla radice del repository:
    python scripts/render_images.py            # tutte le immagini
    python scripts/render_images.py 3d         # solo i render 3D
Gruppi: 3d, copper, layout, schematic.

Render 3D: qualita' alta, sfondo trasparente (si leggono sia col tema chiaro sia con quello scuro di GitHub).
Viste del rame: SVG di KiCad convertito in PNG con Microsoft Edge headless (sfondo bianco).
"""
import os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PCB = os.path.join(ROOT, "PCB", "WaterControl-PCB.kicad_pcb")
SCH = os.path.join(ROOT, "PCB", "WaterControl-PCB.kicad_sch")
IMG = os.path.join(ROOT, "Docs", "images")
KICAD = r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"
EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

# nome file: (argomenti di kicad-cli pcb render)
RENDERS = {
    "pcb-3d.png":    ["--perspective", "--rotate", "-50,0,-20", "--zoom", "1.05", "-w", "1800", "-h", "1000"],
    "pcb-3d-io.png": ["--perspective", "--rotate", "-50,0,160", "--zoom", "1.05", "-w", "1800", "-h", "1000"],
    "pcb-top.png":   ["--side", "top", "--zoom", "1.35", "-w", "1800", "-h", "1100"],
    "pcb-bottom.png": ["--side", "bottom", "--zoom", "1.35", "-w", "1800", "-h", "1100"],
}
COPPER = {  # nome file: livelli
    "pcb-copper-top.png": "F.Cu,Edge.Cuts",
    "pcb-copper-bottom.png": "B.Cu,Edge.Cuts",
}


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("errore: %s\n%s%s" % (" ".join(cmd), r.stdout, r.stderr))


def crop(path, margin=40, white=False):
    """Ritaglia l'immagine sul contenuto con un margine uniforme."""
    from PIL import Image, ImageChops
    im = Image.open(path).convert("RGBA")
    if white:
        bg = Image.new("RGBA", im.size, (255, 255, 255, 255))
        box = ImageChops.difference(im, bg).convert("L").point(lambda v: 255 if v > 8 else 0).getbbox()
    else:
        box = im.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox()
    if not box:
        return
    l, t, r, b = box
    im.crop((max(l - margin, 0), max(t - margin, 0), min(r + margin, im.width), min(b + margin, im.height))).save(path)


def render_3d():
    def one(item):
        name, args = item
        run([KICAD, "pcb", "render", "--quality", "high", "--background", "transparent",
             *args, "-o", os.path.join(IMG, name), PCB])
        crop(os.path.join(IMG, name))
        return name
    with ThreadPoolExecutor(2) as ex:
        for name in ex.map(one, RENDERS.items()):
            print("3D     ", name)


def copper():
    tmp = tempfile.mkdtemp(prefix="wc_img_")
    for name, layers in COPPER.items():
        svg = os.path.join(tmp, name.replace(".png", ".svg"))
        extra = []  # bottom visto dall'alto, come nel PCB editor
        run([KICAD, "pcb", "export", "svg", "--mode-single", "--layers", layers, "--page-size-mode", "2",
             "--exclude-drawing-sheet", *extra, "-o", svg, PCB])
        html = os.path.join(tmp, name.replace(".png", ".html"))
        with open(html, "w", encoding="utf8") as f:
            f.write('<html><body style="margin:0;background:#fff">'
                    '<img src="%s" style="width:1400px;height:850px;object-fit:contain;display:block"></body></html>'
                    % os.path.basename(svg))
        run([EDGE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--window-size=1400,850",
             "--screenshot=" + os.path.join(IMG, name), "file:///" + html.replace("\\", "/")])
        crop(os.path.join(IMG, name), margin=24, white=True)
        print("rame   ", name)


def layout():
    run([KICAD, "pcb", "export", "svg", "--mode-single", "--layers", "F.Cu,B.Cu,F.Silkscreen,Edge.Cuts",
         "--page-size-mode", "2", "--exclude-drawing-sheet", "-o", os.path.join(IMG, "pcb-layout.svg"), PCB])
    print("layout  pcb-layout.svg")


def schematic():
    run([KICAD, "sch", "export", "svg", "-o", os.path.join(IMG, "schematic"), SCH])
    print("schema  schematic/*.svg")


GROUPS = {"3d": render_3d, "copper": copper, "layout": layout, "schematic": schematic}

if __name__ == "__main__":
    for g in (sys.argv[1:] or list(GROUPS)):
        GROUPS[g]()
