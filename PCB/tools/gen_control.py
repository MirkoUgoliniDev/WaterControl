# -*- coding: utf-8 -*-
"""Genera Control.kicad_sch (rele' K1/K2 + ULN2003A), aggiorna MCU.kicad_sch e il foglio radice."""
import re, uuid, os, io

PROJ = os.path.dirname(os.path.dirname(os.path.abspath(__file__))).replace("\\", "/")  # cartella PCB/
KSYM = r"C:/Program Files/KiCad/10.0/share/kicad/symbols"
ROOT_UUID = "042799f4-6386-4410-ba07-9959dfcce331"
MCU_SHEET_UUID = "d07f99e3-6a1f-4f9d-be04-615130d4d4d0"
NS = uuid.UUID("6ba7b810-9dad-11d1-80b4-00c04fd430c8")
def U(key): return str(uuid.uuid5(NS, "watercontrol-control/" + key))
CTRL_SHEET_UUID = U("sheet")
CTRL_FILE_UUID = U("file")

# ---------------- S-expression mini parser ----------------
def tokenize(s):
    i, n = 0, len(s)
    while i < n:
        c = s[i]
        if c.isspace(): i += 1; continue
        if c in "()": yield c; i += 1; continue
        if c == '"':
            j = i + 1
            while True:
                if s[j] == "\\": j += 2; continue
                if s[j] == '"': break
                j += 1
            yield s[i:j+1]; i = j + 1; continue
        j = i
        while j < n and not s[j].isspace() and s[j] not in "()": j += 1
        yield s[i:j]; i = j

def parse(s):
    stack = [[]]
    for t in tokenize(s):
        if t == "(": stack.append([])
        elif t == ")":
            l = stack.pop(); stack[-1].append(l)
        else: stack[-1].append(t)
    return stack[0]

def ser(node, ind=0):
    if isinstance(node, str): return node
    if all(isinstance(x, str) for x in node):
        return "(" + " ".join(node) + ")"
    out = "(" + (node[0] if isinstance(node[0], str) else ser(node[0], ind+1))
    for x in node[1:]:
        if isinstance(x, str): out += " " + x
        else: out += "\n" + "\t"*(ind+1) + ser(x, ind+1)
    return out + ")"

def find_symbol(tree, name):
    for x in tree:
        if isinstance(x, list) and x and x[0] == "symbol" and x[1] == '"%s"' % name: return x
    return None

def props(sym):
    return [x for x in sym if isinstance(x, list) and x[0] == "property"]

def flatten(lib, name):
    """Return flattened symbol node named Lib:Name (derived symbols merged into parent)."""
    tree = parse(io.open("%s/%s.kicad_sym" % (KSYM, lib), encoding="utf8").read())[0]
    child = find_symbol(tree, name)
    ext = [x for x in child if isinstance(x, list) and x[0] == "extends"]
    if ext:
        parent_name = ext[0][1].strip('"')
        parent = find_symbol(tree, parent_name)
        import copy
        merged = copy.deepcopy(parent)
        # override / add properties from child
        cprops = {p[1]: p for p in props(child)}
        for i, x in enumerate(merged):
            if isinstance(x, list) and x[0] == "property" and x[1] in cprops:
                merged[i] = copy.deepcopy(cprops.pop(x[1]))
        last_prop = max(i for i, x in enumerate(merged) if isinstance(x, list) and x[0] == "property")
        for p in cprops.values():
            last_prop += 1; merged.insert(last_prop, copy.deepcopy(p))
        # rename sub-units
        for x in merged:
            if isinstance(x, list) and x[0] == "symbol":
                x[1] = '"' + x[1].strip('"').replace(parent_name, name, 1) + '"'
        sym = merged
    else:
        import copy
        sym = copy.deepcopy(child)
    sym[1] = '"%s:%s"' % (lib, name)
    return ser(sym, 0)

def extract_block(text, start_marker):
    i = text.find(start_marker); assert i >= 0, start_marker
    d = 0; j = i
    while True:
        if text[j] == "(": d += 1
        elif text[j] == ")":
            d -= 1
            if d == 0: break
        j += 1
    return text[i:j+1]

mcu_text = io.open(PROJ + "/MCU.kicad_sch", encoding="utf8").read()
PWR5 = extract_block(mcu_text, '(symbol "power:+5V"')
PWRGND = extract_block(mcu_text, '(symbol "power:GND"')

lib_symbols = [
    flatten("Transistor_Array", "ULN2003A"),
    flatten("Relay", "G2RL-1-E"),
    flatten("Relay", "G2RL-1A-E"),
    flatten("Device", "C"),
    flatten("Device", "C_Polarized"),
    flatten("Device", "Fuse"),
    flatten("Device", "Varistor"),
    flatten("Connector", "Screw_Terminal_01x02"),
    flatten("Connector", "Screw_Terminal_01x03"),
    flatten("Isolator", "PC817"),
    flatten("Device", "R"),
    flatten("Device", "D"),
    PWR5, PWRGND, extract_block(mcu_text, '(symbol "power:+3V3"'),
]

# ---------------- schematic content ----------------
out = []
def w(s): out.append(s)
FIELD_POS_EXTRA = {}
PATH = "/%s/%s" % (ROOT_UUID, CTRL_SHEET_UUID)

FIELD_POS = {  # ref: (dx_ref, dy_ref, dx_val, dy_val) rispetto all'origine del simbolo
    "U3": (0.0, -13.5, 0.0, 19.0), "K1": (0.0, -11.5, 0.0, 12.0), "K2": (0.0, -11.5, 0.0, 12.0),
    "C1": (-2.5, -6.0, -2.5, 6.0), "C2": (2.5, -6.0, 2.5, 6.0), "F1": (0.0, -3.0, 0.0, 3.0),
    "RV1": (-3.0, -6.5, -3.0, 6.5), "RV2": (3.0, -6.5, 3.0, 6.5), "J3": (5.0, -4.0, 5.0, 4.5), "J4": (5.0, -5.0, 5.0, 5.5), "J5": (5.0, -5.0, 5.0, 5.5),
    "U4": (0.0, -6.5, 0.0, 7.0), "U5": (0.0, -6.5, 0.0, 7.0),
    "R1": (0.0, -2.5, 0.0, 2.5), "R3": (0.0, -2.5, 0.0, 2.5), "R2": (3.5, -1.0, 3.5, 1.5), "R4": (3.5, -1.0, 3.5, 1.5),
    "D1": (-4.5, -1.0, -4.5, 1.5), "D2": (-4.5, -1.0, -4.5, 1.5), "C3": (3.0, -1.0, 3.0, 1.5), "C4": (3.0, -1.0, 3.0, 1.5),
    "C6": (0.0, -6.5, 0.0, -9.0), "C7": (0.0, -6.5, 0.0, 6.5), "C8": (0.0, -6.5, 0.0, -9.0), "C9": (0.0, -6.5, 0.0, 6.5),
    "D4": (-3.5, -6.5, -3.5, 6.5), "F2": (0.0, -3.0, 0.0, 3.0), "PS1": (0.0, -12.5, 0.0, 13.0), "J1": (-5.0, -5.0, -5.0, 5.0),
    "R5": (0.0, -2.5, 0.0, 2.5), "R6": (3.5, -1.0, 3.5, 1.5), "D3": (0.0, -2.5, 0.0, 2.5), "C5": (-3.5, -1.0, -3.5, 1.5), "SW1": (4.0, -1.0, 4.0, 1.5),
}
def symbol(ref, lib_id, x, y, rot, value, footprint, extra=None, pins=(), datasheet="", hide_val=False, mirror=False):
    uid = U("sym/" + ref)
    rx, ry, vx, vy = FIELD_POS.get(ref, (2.54, -3.0, 2.54, 3.0))
    if rot == 90 and ref not in FIELD_POS: rx, ry, vx, vy = (3.0, -2.5, 3.0, 2.5)
    w('(symbol (lib_id "%s") (at %.2f %.2f %d)%s (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced no) (uuid "%s")' % (lib_id, x, y, rot, " (mirror y)" if mirror else "", uid))
    w('(property "Reference" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))))' % (ref, x + rx, y + ry))
    w('(property "Value" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))%s))' % (value, x + vx, y + vy, " (hide yes)" if hide_val else ""))
    w('(property "Footprint" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (footprint, x, y))
    w('(property "Datasheet" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (datasheet, x, y))
    for k, v in (extra or {}).items():
        w('(property "%s" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (k, v, x, y))
    for p in pins:
        w('(pin "%s" (uuid "%s"))' % (p, U("pin/%s/%s" % (ref, p))))
    w('(instances (project "WaterControl-PCB" (path "%s" (reference "%s") (unit 1))))' % (PATH, ref))
    w(')')
    return uid

pwr_n = [0]
def power(kind, x, y):
    pwr_n[0] += 1
    ref = "#PWR1%02d" % pwr_n[0]
    w('(symbol (lib_id "power:%s") (at %.2f %.2f 0) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes) (uuid "%s")' % (kind, x, y, U("pwr/" + ref)))
    w('(property "Reference" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (ref, x, y))
    dy = -3.0 if kind != "GND" else 3.0
    w('(property "Value" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))))' % (kind, x, y + dy))
    w('(property "Footprint" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (x, y))
    w('(property "Datasheet" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (x, y))
    w('(pin "1" (uuid "%s"))' % U("pwrpin/" + ref))
    w('(instances (project "WaterControl-PCB" (path "%s" (reference "%s") (unit 1))))' % (PATH, ref))
    w(')')

wire_n = [0]
def wire(*pts):
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        wire_n[0] += 1
        w('(wire (pts (xy %.2f %.2f) (xy %.2f %.2f)) (stroke (width 0) (type default)) (uuid "%s"))' % (x1, y1, x2, y2, U("wire/%d" % wire_n[0])))

lab_n = [0]
def label(name, x, y, rot=0):
    lab_n[0] += 1
    j = "left" if rot == 0 else ("right" if rot == 180 else "left")
    w('(label "%s" (at %.2f %.2f %d) (effects (font (size 1.27 1.27)) (justify %s bottom)) (uuid "%s"))' % (name, x, y, rot, j, U("lab/%d" % lab_n[0])))

def hlabel(name, shape, x, y, rot):
    j = "left" if rot == 0 else "right"
    w('(hierarchical_label "%s" (shape %s) (at %.2f %.2f %d) (effects (font (size 1.27 1.27)) (justify %s)) (uuid "%s"))' % (name, shape, x, y, rot, j, U("hlab/" + name)))

nc_n = [0]
def nc(x, y):
    nc_n[0] += 1
    w('(no_connect (at %.2f %.2f) (uuid "%s"))' % (x, y, U("nc/%d" % nc_n[0])))

def junction(x, y):
    w('(junction (at %.2f %.2f) (diameter 0) (color 0 0 0 0) (uuid "%s"))' % (x, y, U("junc/%.2f/%.2f" % (x, y))))

txt_n = [0]
def text(s, x, y, size=1.5):
    txt_n[0] += 1
    w('(text "%s" (exclude_from_sim no) (at %.2f %.2f 0) (effects (font (size %.1f %.1f)) (justify left bottom)) (uuid "%s"))' % (s, x, y, size, size, U("text/%d" % txt_n[0])))

G5RL_DS = "C:/Lavori/ESP-IDF/WaterControl/Firmware/docs/Rele/G5RL.pdf"

# --- U3 ULN2003A ---
symbol("U3", "Transistor_Array:ULN2003A", 66.04, 101.60, 0, "ULN2003A", "Package_DIP:DIP-16_W7.62mm",
       {"Manufacturer": "Texas Instruments", "MPN": "ULN2003AN"},
       pins=[str(i) for i in range(1, 17)], datasheet="http://www.ti.com/lit/ds/symlink/uln2003a.pdf")
wire((55.88, 96.52), (50.80, 96.52)); hlabel("RELAY_K1", "input", 50.80, 96.52, 180)
wire((55.88, 99.06), (50.80, 99.06)); hlabel("RELAY_K2", "input", 50.80, 99.06, 180)
for yy in (101.60, 104.14, 106.68, 109.22, 111.76):
    nc(55.88, yy); nc(76.20, yy)
wire((66.04, 116.84), (66.04, 121.92)); power("GND", 66.04, 121.92)
wire((76.20, 91.44), (78.74, 91.44), (78.74, 88.90)); power("+5V", 78.74, 88.90)
# O1 -> K1 coil A2, O2 -> K2 coil A2
wire((76.20, 96.52), (104.14, 96.52), (104.14, 91.44))
wire((76.20, 99.06), (96.52, 99.06), (96.52, 142.24), (104.14, 142.24), (104.14, 137.16))

# --- K1 SPDT (direzione) ---
symbol("K1", "Relay:G2RL-1-E", 109.22, 83.82, 0, "G5RL-1-E-HR-5VDC", "Relay_THT:Relay_SPDT_Omron_G2RL-1-E",
       {"Manufacturer": "Omron", "MPN": "G5RL-1-E-HR-5VDC", "Note": "SPDT 16A, bobina 5VDC 80mA; footprint identico al G2RL-1-E"},
       pins=["11", "12", "14", "A1", "A2"], datasheet=G5RL_DS)
wire((104.14, 76.20), (104.14, 71.12)); power("+5V", 104.14, 71.12)
wire((111.76, 76.20), (111.76, 68.58)); label("CHIUDI", 111.76, 68.58, 90)
wire((116.84, 76.20), (116.84, 68.58)); label("APRI", 116.84, 68.58, 90)
wire((114.30, 91.44), (114.30, 99.06), (121.92, 99.06)); label("MOTORE", 121.92, 99.06, 0)

# --- K2 SPST-NO (abilitazione motore) ---
symbol("K2", "Relay:G2RL-1A-E", 109.22, 129.54, 0, "G5RL-1A-E-HR-5VDC", "Relay_THT:Relay_SPST_Omron_G2RL-1A-E",
       {"Manufacturer": "Omron", "MPN": "G5RL-1A-E-HR-5VDC", "Note": "SPST-NO 16A, bobina 5VDC 80mA; footprint identico al G2RL-1A-E"},
       pins=["13", "14", "A1", "A2"], datasheet=G5RL_DS)
wire((104.14, 121.92), (104.14, 116.84)); power("+5V", 104.14, 116.84)
wire((116.84, 121.92), (116.84, 116.84), (121.92, 116.84)); label("MOTORE", 121.92, 116.84, 0)
wire((114.30, 137.16), (114.30, 144.78), (121.92, 144.78)); label("L_FUS", 121.92, 144.78, 0)

# --- decoupling ---
symbol("C1", "Device:C", 88.90, 78.74, 0, "100nF", "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm", pins=["1", "2"])
power("+5V", 88.90, 74.93); power("GND", 88.90, 82.55)
symbol("C2", "Device:C_Polarized", 96.52, 78.74, 0, "100uF/16V", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm", pins=["1", "2"])
power("+5V", 96.52, 74.93); power("GND", 96.52, 82.55)

# --- lato potenza: fusibile, morsetti, MOV ---
symbol("F1", "Device:Fuse", 149.86, 76.20, 90, "T 500mA 5x20", "Fuse:Fuseholder_Cylinder-5x20mm_Schurter_0031_8201_Horizontal_Open",
       {"Note": "Fusibile circuito valvola: Caleffi 644 24VAC 8VA = 0,33A -> T 500mA; ricalcolare per altre valvole"}, pins=["1", "2"])
wire((146.05, 76.20), (140.97, 76.20)); label("L_FUS", 140.97, 76.20, 180)
wire((153.67, 76.20), (160.02, 76.20))
symbol("J3", "Connector:Screw_Terminal_01x02", 165.10, 76.20, 0, "ALIM_VALVOLA", "Connector_Phoenix_MC:PhoenixContact_MC_1,5_2-G-3.5_1x02_P3.50mm_Horizontal",
       {"Note": "1 = L/+ alimentazione valvola, 2 = N/- (24VAC/DC o 230VAC)"}, pins=["1", "2"])
wire((160.02, 78.74), (140.97, 78.74)); label("N", 140.97, 78.74, 180)
symbol("J4", "Connector:Screw_Terminal_01x03", 165.10, 91.44, 0, "VALVOLA", "Connector_Phoenix_MC:PhoenixContact_MC_1,5_3-G-3.5_1x03_P3.50mm_Horizontal",
       {"Note": "1 = comune valvola, 2 = APRI, 3 = CHIUDI"}, pins=["1", "2", "3"])
wire((160.02, 88.90), (140.97, 88.90)); label("N", 140.97, 88.90, 180)
wire((160.02, 91.44), (140.97, 91.44)); label("APRI", 140.97, 91.44, 180)
wire((160.02, 93.98), (140.97, 93.98)); label("CHIUDI", 140.97, 93.98, 180)
MOV_DS = "C:/Lavori/ESP-IDF/WaterControl/Firmware/docs/MOV/24V/SIOV_Leaded_StandarD.pdf"
MOV_FP = "Varistor:RV_Disc_D15.5mm_W5mm_P7.5mm"
symbol("RV1", "Device:Varistor", 149.86, 111.76, 0, "S14K30", MOV_FP,
       {"Manufacturer": "TDK/EPCOS", "MPN": "B72214S0300K101", "Note": "MOV 24V su alimentazione valvola (L_FUS-N): transitori di rete. Per 230VAC sostituire con S14K275"},
       pins=["1", "2"], datasheet=MOV_DS)
wire((149.86, 107.95), (149.86, 104.14), (140.97, 104.14)); label("L_FUS", 140.97, 104.14, 180)
wire((149.86, 115.57), (149.86, 119.38), (140.97, 119.38)); label("N", 140.97, 119.38, 180)
symbol("RV2", "Device:Varistor", 162.56, 111.76, 0, "S14K30", MOV_FP,
       {"Manufacturer": "TDK/EPCOS", "MPN": "B72214S0300K101", "Note": "MOV 24V sul carico (MOTORE-N): assorbe l'extratensione induttiva all'apertura di K2. Per 230VAC sostituire con S14K275"},
       pins=["1", "2"], datasheet=MOV_DS)
wire((162.56, 107.95), (162.56, 104.14), (170.18, 104.14)); label("MOTORE", 170.18, 104.14, 0)
wire((162.56, 115.57), (162.56, 119.38), (170.18, 119.38)); label("N", 170.18, 119.38, 0)
text("RV1/RV2: varistori TDK S14K30 (30Vrms/38Vdc) per valvola a 24V. Con valvola a 230VAC vanno sostituiti (S14K275).", 40.00, 172.00)


# --- feedback posizione valvola: micro ausiliario (Caleffi 644 fili 4/5/6) -> 2 canali optoisolati ---
def fb_channel(n, y0, uref, rin, dref, rpu, cref, netin, hname):
    # ingresso 24VAC: FBx_IN -> R (4k7 0,5W) -> LED PC817 (A pin1) ; K pin2 -> N ; D antiparallelo sul LED
    symbol(rin, "Device:R", 193.04, y0, 90, "4k7 0.5W", "Resistor_THT:R_Axial_DIN0309_L9.0mm_D3.2mm_P12.70mm_Horizontal",
           {"Note": "24VAC: If = 4,8mA. Con valvola 230VAC: 47k 2W (o 2x22k 1W in serie)"}, pins=["1", "2"])
    wire((189.23, y0), (185.42, y0)); label(netin, 185.42, y0, 180)
    wire((196.85, y0), (200.66, y0))
    symbol(uref, "Isolator:PC817", 208.28, y0 + 2.54, 0, "PC817", "Package_DIP:DIP-4_W7.62mm",
           {"Manufacturer": "Sharp", "MPN": "PC817X2NSZ0F", "Note": "Isolamento 5kV fra lato valvola (24VAC) e ESP32"}, pins=["1", "2", "3", "4"],
           datasheet="https://global.sharp/products/device/lineup/data/pdf/datasheet/pc817xnnsz_e.pdf")
    symbol(dref, "Device:D", 198.12, y0 + 2.54, 270, "1N4148", "Diode_THT:D_DO-35_SOD27_P7.62mm_Horizontal",
           {"Note": "Antiparallelo al LED: limita la tensione inversa (max 6V) sulla semionda negativa"}, pins=["1", "2"])
    wire((198.12, y0 - 1.27), (198.12, y0)); junction(198.12, y0)
    wire((198.12, y0 + 6.35), (198.12, y0 + 5.08)); junction(198.12, y0 + 5.08)
    wire((200.66, y0 + 5.08), (185.42, y0 + 5.08)); label("N", 185.42, y0 + 5.08, 180)
    # uscita: fototransistor E -> GND, C -> GPIO con pull-up 22k a +3V3 e 4,7uF (filtro 50Hz, attivo basso)
    wire((215.90, y0 + 5.08), (220.98, y0 + 5.08), (220.98, y0 + 7.62)); power("GND", 220.98, y0 + 7.62)
    wire((215.90, y0), (233.68, y0)); hlabel(hname, "output", 233.68, y0, 0)
    symbol(rpu, "Device:R", 226.06, y0 - 5.08, 0, "22k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal", pins=["1", "2"])
    wire((226.06, y0 - 1.27), (226.06, y0)); junction(226.06, y0)
    wire((226.06, y0 - 8.89), (226.06, y0 - 10.16)); power("+3V3", 226.06, y0 - 10.16)
    symbol(cref, "Device:C", 228.60, y0 + 3.81, 0, "4.7uF", "Capacitor_THT:C_Rect_L7.0mm_W2.5mm_P5.00mm",
           {"Note": "Con 22k: tau = 100ms, filtra le semionde 50Hz del fototransistor. Livello: basso = contatto chiuso"}, pins=["1", "2"])
    junction(228.60, y0)
    power("GND", 228.60, y0 + 7.62)

fb_channel(1, 76.20, "U4", "R1", "D1", "R2", "C3", "FB1_IN", "FB_APERTA")
fb_channel(2, 111.76, "U5", "R3", "D2", "R4", "C4", "FB2_IN", "FB_CHIUSA")
symbol("J5", "Connector:Screw_Terminal_01x03", 254.00, 96.52, 0, "FEEDBACK", "Connector_Phoenix_MC:PhoenixContact_MC_1,5_3-G-3.5_1x03_P3.50mm_Horizontal",
       {"Note": "Micro ausiliario valvola: 1 = COM (Caleffi 5 Bianco, riceve L_FUS), 2 = NO (6 Verde, chiuso a valvola aperta ~80%), 3 = NC (4 Rosso)"}, pins=["1", "2", "3"])
wire((248.92, 93.98), (241.30, 93.98)); label("L_FUS", 241.30, 93.98, 180)
wire((248.92, 96.52), (241.30, 96.52)); label("FB1_IN", 241.30, 96.52, 180)
wire((248.92, 99.06), (241.30, 99.06)); label("FB2_IN", 241.30, 99.06, 180)
text("Feedback (Caleffi 644, fili 4 Rosso / 5 Bianco / 6 Verde = micro ausiliario in scambio, 0,8A 230V, chiude all'80% di apertura):", 40.00, 178.00)
text("il micro e' alimentato dal 24VAC della valvola (L_FUS) e pilota due PC817. FB_APERTA (NO) e FB_CHIUSA (NC) sono attivi BASSI sul GPIO.", 40.00, 182.00)
text("Verificare con il tester quale filo e' il comune del micro prima del cablaggio. Con valvola 230VAC: R1/R3 = 47k 2W e distanze >= 8mm.", 40.00, 186.00)
text("Entrambi bassi o entrambi alti = guasto/cablaggio (contatto in scambio). Tempo corsa Caleffi: 40 s (10 s versioni *): timeout firmware.", 40.00, 190.00)

# --- note ---
text("Blocco di controllo valvola a 3 punti: K1 (SPDT) sceglie APRI/CHIUDI, K2 (SPST-NO) abilita il motore.", 40.00, 40.00)
text("Bobine 5VDC pilotate da U3 ULN2003A (COM a +5V = diodi di ricircolo interni). GPIO ESP32 -> IN1/IN2.", 40.00, 44.00)
text("Firmware: diseccitare K2, attendere, commutare K1, attendere, rieccitare K2. Mai cambiare K1 sotto carico.", 40.00, 48.00)
text("Lato potenza (F1, K1/K2 contatti, RV1, J3, J4): se 230VAC servono distanze di isolamento >= 8 mm verso 5V/ESP32,", 40.00, 160.00)
text("nessun rame sotto i rele' fra bobina e contatti, morsetti certificati. Collaudo solo da personale qualificato.", 40.00, 164.00)
text("K1 NC = CHIUDI (stato di riposo), K1 NO = APRI. Contatti -E: usare entrambi i terminali di ogni contatto (footprint gia' doppio).", 40.00, 168.00)

sch = []
sch.append('(kicad_sch (version 20250114) (generator "eeschema") (generator_version "10.0")')
sch.append('(uuid "%s")' % CTRL_FILE_UUID)
sch.append('(paper "A4")')
sch.append('(title_block (title "WaterControl") (rev "0.1") (comment 1 "Controllo valvola - rele K1/K2 + ULN2003A") (comment 2 "Generato 2026-09-07 da docs/Rele/README.md"))')
sch.append('(lib_symbols')
sch.extend(lib_symbols)
sch.append(')')
sch.extend(out)
sch.append(')')
io.open(PROJ + "/Control.kicad_sch", "w", encoding="utf8", newline="\n").write("\n".join(sch) + "\n")
print("Control.kicad_sch scritto, sheet uuid", CTRL_SHEET_UUID)

# ---------------- MCU.kicad_sch: IO4 / IO5 -> etichette gerarchiche ----------------
m = mcu_text
for y, name, shape in ((86.36, "RELAY_K1", "output"), (88.90, "RELAY_K2", "output"), (91.44, "FB_APERTA", "input"), (104.14, "FB_CHIUSA", "input"), (99.06, "RS485_TX", "output"), (101.60, "RS485_RX", "input")):
    pat = re.compile(r'\(no_connect \(at 104\.14 %.2f\) \(uuid "[^"]*"\)\)\n' % y)
    assert pat.search(m), y
    repl = ('(wire (pts (xy 104.14 %.2f) (xy 99.06 %.2f)) (stroke (width 0) (type default)) (uuid "%s"))\n'
            '(hierarchical_label "%s" (shape %s) (at 99.06 %.2f 180) (effects (font (size 1.27 1.27)) (justify right)) (uuid "%s"))\n'
            % (y, y, U("mcuwire/" + name), name, shape, y, U("mcuhlab/" + name)))
    m = pat.sub(repl, m, count=1)
import re as _re
for y, name in ((78.74, "RS485_TX"), (81.28, "RS485_RX")):
    pat = _re.compile(r'\(wire \(pts \(xy 119\.38 %.2f\) \(xy 124\.46 %.2f\)\)[^\n]*\n\(hierarchical_label "%s"[^\n]*\n' % (y, y, name))
    assert pat.search(m), name
    m = pat.sub('(no_connect (at 119.38 %.2f) (uuid "%s"))\n' % (y, U("nc/console/" + name)), m, count=1)
m = m.replace('(text "GPIO liberi marcati non-connessi: rimuovere il flag sui pin che si useranno."',
              '(text "Mappa pin = main.cpp firmware: IO5 K1 dir, IO6 K2 enable, IO7 FB_APERTA, IO8 FB_CHIUSA (riserva), IO17 RS485 TX, IO18 RS485 RX (UART2), IO4 LED, IO15 pulsante."')
io.open(PROJ + "/MCU.kicad_sch", "w", encoding="utf8", newline="\n").write(m)
print("MCU.kicad_sch aggiornato")

# ---------------- radice: pin sul foglio MCU + nuovo foglio Control ----------------
r = io.open(PROJ + "/WaterControl-PCB.kicad_sch", encoding="utf8").read()
assert "Control.kicad_sch" not in r, "foglio Control gia' presente"
mcu_pins = ('(pin "RELAY_K1" output (at 88.90 129.54 0) (effects (font (size 1.27 1.27)) (justify right)) (uuid "%s"))\n'
            '(pin "RELAY_K2" output (at 88.90 134.62 0) (effects (font (size 1.27 1.27)) (justify right)) (uuid "%s"))\n'
            '(pin "FB_APERTA" input (at 88.90 139.70 0) (effects (font (size 1.27 1.27)) (justify right)) (uuid "%s"))\n'
            '(pin "FB_CHIUSA" input (at 88.90 144.78 0) (effects (font (size 1.27 1.27)) (justify right)) (uuid "%s"))\n'
            % (U("rootpin/mcu/K1"), U("rootpin/mcu/K2"), U("rootpin/mcu/FB1"), U("rootpin/mcu/FB2")))
old_mcu = '(sheet (at 50.80 101.60) (size 38.10 38.10)'
assert old_mcu in r
r = r.replace(old_mcu, '(sheet (at 50.80 101.60) (size 38.10 50.80)')
r = r.replace('(property "Sheetfile" "MCU.kicad_sch" (at 50.80 141.70 0)', '(property "Sheetfile" "MCU.kicad_sch" (at 50.80 154.40 0)')
anchor = '(instances (project "WaterControl-PCB" (path "/%s" (page "3"))))' % ROOT_UUID
assert anchor in r
r = r.replace(anchor, mcu_pins + anchor)
ctrl_sheet = (
    '(sheet (at 139.70 152.40) (size 38.10 25.40) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes) (stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0000)) (uuid "%s")\n'
    '(property "Sheetname" "Control" (at 139.70 151.40 0) (effects (font (size 1.27 1.27)) (justify left bottom)))\n'
    '(property "Sheetfile" "Control.kicad_sch" (at 139.70 179.80 0) (effects (font (size 1.27 1.27)) (justify left top)))\n'
    '(pin "RELAY_K1" input (at 139.70 157.48 180) (effects (font (size 1.27 1.27)) (justify left)) (uuid "%s"))\n'
    '(pin "RELAY_K2" input (at 139.70 162.56 180) (effects (font (size 1.27 1.27)) (justify left)) (uuid "%s"))\n'
    '(pin "FB_APERTA" output (at 139.70 167.64 180) (effects (font (size 1.27 1.27)) (justify left)) (uuid "%s"))\n'
    '(pin "FB_CHIUSA" output (at 139.70 172.72 180) (effects (font (size 1.27 1.27)) (justify left)) (uuid "%s"))\n'
    '(instances (project "WaterControl-PCB" (path "/%s" (page "5"))))\n'
    ')\n' % (CTRL_SHEET_UUID, U("rootpin/ctrl/K1"), U("rootpin/ctrl/K2"), U("rootpin/ctrl/FB1"), U("rootpin/ctrl/FB2"), ROOT_UUID))
wires = ""
for name, y0, xm, y1, k in (("RELAY_K1", 129.54, 111.76, 157.48, "a"), ("RELAY_K2", 134.62, 106.68, 162.56, "b"),
                            ("FB_APERTA", 139.70, 101.60, 167.64, "c"), ("FB_CHIUSA", 144.78, 96.52, 172.72, "d")):
    for i, (p, q) in enumerate((((88.90, y0), (xm, y0)), ((xm, y0), (xm, y1)), ((xm, y1), (139.70, y1)))):
        wires += '(wire (pts (xy %.2f %.2f) (xy %.2f %.2f)) (stroke (width 0) (type default)) (uuid "%s"))\n' % (p[0], p[1], q[0], q[1], U("rootwire/%s/%d" % (k, i)))
    wires += '(label "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (justify left bottom)) (uuid "%s"))\n' % (name, 93.98, y0, U("rootlab/" + name))
old_txt = '(text "Scheletro: fogli Power / MCU / RS485. Alimentazione e GPIO da completare." (exclude_from_sim no) (at 50.80 160.00 0)'
assert old_txt in r
r = r.replace(old_txt, '(text "Scheletro: fogli Power / MCU / RS485 / Control (rele valvola + feedback optoisolato). Alimentazione da completare." (exclude_from_sim no) (at 50.80 190.00 0)')
r = r.replace('(sheet_instances (path "/" (page "1")))', ctrl_sheet + wires + '(sheet_instances (path "/" (page "1")))')
io.open(PROJ + "/WaterControl-PCB.kicad_sch", "w", encoding="utf8", newline="\n").write(r)
print("radice aggiornata")

# ---------------- MCU.kicad_sch: LED di stato (IO4) e pulsante provisioning (IO15) ----------------
m = io.open(PROJ + "/MCU.kicad_sch", encoding="utf8").read()
for y in (83.82, 93.98):
    pat = re.compile(r'\(no_connect \(at 104\.14 %.2f\) \(uuid "[^"]*"\)\)\n' % y)
    assert pat.search(m), y
    m = pat.sub('', m, count=1)
i = m.index('(symbol (lib_id "ESP32_S3_N16R8:ESP32_S3_N16R8")')
j = m.rfind(")", 0, i)
m = m[:j] + "\n".join([flatten("Device", "R"), flatten("Device", "LED"), flatten("Device", "C"), flatten("Switch", "SW_Push")]) + "\n" + m[j:]
out = []
PATH = "/%s/%s" % (ROOT_UUID, MCU_SHEET_UUID)
# LED: IO4 -> R5 1k -> D3 -> GND (acceso = GPIO alto)
wire((104.14, 83.82), (93.98, 83.82))
symbol("R5", "Device:R", 90.17, 83.82, 90, "1k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal", pins=["1", "2"])
wire((86.36, 83.82), (82.55, 83.82))
symbol("D3", "Device:LED", 78.74, 83.82, 0, "LED verde 3mm", "LED_THT:LED_D3.0mm", {"Note": "LED di stato (status_led): IO4 alto = acceso, ~2mA"}, pins=["1", "2"])
wire((74.93, 83.82), (72.39, 83.82), (72.39, 86.36)); power("GND", 72.39, 86.36)
# Pulsante: IO15 con pull-up 10k a +3V3, 100nF antirimbalzo, SW1 verso GND (premuto = basso)
wire((104.14, 93.98), (59.69, 93.98))
symbol("R6", "Device:R", 64.77, 88.90, 0, "10k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal", pins=["1", "2"])
wire((64.77, 92.71), (64.77, 93.98)); junction(64.77, 93.98)
power("+3V3", 64.77, 85.09)
symbol("SW1", "Switch:SW_Push", 64.77, 99.06, 90, "PROVISIONING", "Button_Switch_THT:SW_TH_Tactile_Omron_B3F-100x",
       {"Note": "Tenere premuto all'avvio per forzare il captive portal / reset configurazione (da implementare nel firmware)"}, pins=["1", "2"])
symbol("C5", "Device:C", 59.69, 99.06, 0, "100nF", "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm", pins=["1", "2"])
wire((59.69, 95.25), (59.69, 93.98))
wire((59.69, 102.87), (59.69, 104.14), (64.77, 104.14), (64.77, 106.68)); junction(64.77, 104.14); power("GND", 64.77, 106.68)
text("IO4: LED di stato. IO15: pulsante provisioning (attivo basso, pull-up 10k + 100nF). Console USB/UART0 (TX/RX) libera: RS485 su IO17/IO18 = UART2 del firmware.", 40.00, 156.00)
k = m.rstrip().rfind(")")
m = m[:k] + "\n".join(out) + "\n" + m[k:]
io.open(PROJ + "/MCU.kicad_sch", "w", encoding="utf8", newline="\n").write(m)
print("MCU.kicad_sch: LED e pulsante aggiunti")

# ---------------- RS485.kicad_sch: J2 a 5 poli con +12V / 0V per il contatore ----------------
rs = io.open(PROJ + "/RS485.kicad_sch", encoding="utf8").read()
RS_SHEET_UUID = "590eafcd-f8c1-4e10-82a2-dbcd008248a0"
i = rs.index('(symbol (lib_id "Waveshare_TTL_TO_RS485_C:Waveshare_TTL_TO_RS485_C")')
j = rs.rfind(")", 0, i)
rs = rs[:j] + "\n".join([flatten("Connector", "Screw_Terminal_01x05"), flatten("power", "+12V"), flatten("power", "GNDPWR")]) + "\n" + rs[j:]
a = rs.index('(symbol (lib_id "Connector:Screw_Terminal_01x03")')
b = rs.index('(label "PE" (at 142.24 91.44 180)')
b = rs.index("\n", b) + 1
out = []
PATH = "/%s/%s" % (ROOT_UUID, RS_SHEET_UUID)
symbol("J2", "Connector:Screw_Terminal_01x05", 152.40, 88.90, 0, "RS485_BUS_12V", "Connector_Phoenix_MC:PhoenixContact_MC_1,5_5-G-3.5_1x05_P3.50mm_Horizontal",
       {"Note": "1 = A+, 2 = B-, 3 = PE (rif. isolato RS485), 4 = +12V contatore (rosso), 5 = 0V contatore (nero)"}, pins=["1", "2", "3", "4", "5"])
wire((147.32, 83.82), (142.24, 83.82)); label("A+", 142.24, 83.82, 180)
wire((147.32, 86.36), (142.24, 86.36)); label("B-", 142.24, 86.36, 180)
wire((147.32, 88.90), (142.24, 88.90)); label("PE", 142.24, 88.90, 180)
wire((147.32, 91.44), (139.70, 91.44)); power("+12V", 139.70, 91.44)
wire((147.32, 93.98), (139.70, 93.98)); power("GNDPWR", 139.70, 93.98)
rs = rs[:a] + "\n".join(out) + "\n" + rs[b:]
rs = rs.replace('(text "J2: 1=A+  2=B-  3=PE (riferimento isolato, NON il GND della logica). Coppia twistata verso il contatore."',
                '(text "J2: 1=A+ 2=B- 3=PE (rif. isolato, NON il GND logica) 4=+12V 5=0V contatore (GNDPWR = ritorno 12V, isolato dal GND logica dal DC/DC). Coppia twistata + coppia alimentazione."')
io.open(PROJ + "/RS485.kicad_sch", "w", encoding="utf8", newline="\n").write(rs)
print("RS485.kicad_sch: J2 5 poli")

# ---------------- Power.kicad_sch: rigenerato (12V in, fusibile, TVS, DC/DC isolato, 5V, fori) ----------------
POWER_SHEET_UUID = "7d6314d6-3989-435b-a8ce-5b7a83e03a18"
POWER_FILE_UUID = "4523411b-1447-46b5-a1e0-2607784bb563"
old_pw = io.open(PROJ + "/Power.kicad_sch", encoding="utf8").read()
PWRFLAG = extract_block(old_pw, '(symbol "power:PWR_FLAG"')

def tdn_symbol(libname):
    name = "TDN_5-2411WI"
    full = ("%s:%s" % (libname, name)) if libname else name
    def prop(k, v, y, hide=False):
        return '(property "%s" "%s" (at 0 %.2f 0) (show_name no) (do_not_autoplace no)%s (effects (font (size 1.27 1.27))))' % (k, v, y, " (hide yes)" if hide else "")
    def pin(t, x, y, ang, nm, num):
        return '(pin %s line (at %.2f %.2f %d) (length 2.54) (name "%s" (effects (font (size 1.27 1.27)))) (number "%s" (effects (font (size 1.27 1.27)))))' % (t, x, y, ang, nm, num)
    return "\n".join([
        '(symbol "%s" (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom yes) (on_board yes)' % full,
        prop("Reference", "PS", 12.70), prop("Value", name, -12.70),
        prop("Footprint", "Converter_DCDC:Converter_DCDC_TRACO_TDN_5-xxxxWI_THT", 0, True),
        prop("Datasheet", "https://www.tracopower.com/sites/default/files/products/datasheets/tdn5wi_datasheet.pdf", 0, True),
        prop("Description", "DC/DC isolato 5 W, 9-36 Vin, 5 V / 1 A, 1600 VDC, DIP 13.2x9.1 mm, Traco TDN 5WI", 0, True),
        prop("ki_keywords", "dcdc isolated traco", 0, True),
        prop("ki_fp_filters", "Converter_DCDC_TRACO_TDN_5*", 0, True),
        '(symbol "%s_0_1" (rectangle (start -10.16 10.16) (end 10.16 -10.16) (stroke (width 0.254) (type default)) (fill (type background))))' % name,
        '(symbol "%s_1_1"' % name,
        pin("power_in", -12.70, 5.08, 0, "+Vin", "1"), pin("input", -12.70, 0, 0, "Remote", "4"), pin("power_in", -12.70, -5.08, 0, "-Vin", "2"),
        pin("power_out", 12.70, 5.08, 180, "+Vout", "7"), pin("no_connect", 12.70, 0, 180, "NC", "5"), pin("power_out", 12.70, -5.08, 180, "-Vout", "6"),
        ")", "(embedded_fonts no))"])

# libreria locale di progetto + tabella
io.open(PROJ + "/WaterControl_local.kicad_sym", "w", encoding="utf8", newline="\n").write(
    '(kicad_symbol_lib (version 20241209) (generator "eeschema") (generator_version "10.0")\n' + tdn_symbol("") + "\n)\n")
io.open(PROJ + "/sym-lib-table", "w", encoding="utf8", newline="\n").write(
    '(sym_lib_table (version 7)\n  (lib (name "WaterControl_local")(type "KiCad")(uri "${KIPRJMOD}/WaterControl_local.kicad_sym")(options "")(descr "Simboli locali del progetto"))\n)\n')

out = []
PATH = "/%s/%s" % (ROOT_UUID, POWER_SHEET_UUID)
# ingresso 12 V
symbol("J1", "Connector:Screw_Terminal_01x02", 55.88, 81.28, 0, "12V_IN", "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal",
       {"Note": "Alimentatore 12 V DC stabilizzato, >= 2 A (guida docs/RS485Module). 1 = +12V, 2 = 0V"}, pins=["1", "2"], mirror=True)
wire((60.96, 81.28), (63.50, 81.28), (63.50, 78.74), (66.04, 78.74))
symbol("F2", "Device:Fuse", 69.85, 78.74, 90, "T 1.25A 5x20", "Fuse:Fuseholder_Cylinder-5x20mm_Schurter_0031_8201_Horizontal_Open",
       {"Note": "Valore da datasheet TDN 5WI (1250 mA slow blow per ingresso 24 V nominale); protegge anche il ramo 12 V del contatore"}, pins=["1", "2"])
wire((73.66, 78.74), (91.44, 78.74)); junction(73.66, 78.74); junction(76.20, 78.74); junction(81.28, 78.74); junction(86.36, 78.74)
wire((73.66, 78.74), (73.66, 73.66)); power("+12V", 73.66, 73.66)
w('(symbol (lib_id "power:PWR_FLAG") (at 68.58 73.66 0) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes) (uuid "%s")' % U("flag/12v"))
w('(property "Reference" "#FLG02" (at 68.58 70.66 0) (effects (font (size 1.27 1.27)) (hide yes)))')
w('(property "Value" "PWR_FLAG" (at 68.58 70.66 0) (effects (font (size 1.27 1.27))))')
w('(property "Footprint" "" (at 68.58 73.66 0) (effects (font (size 1.27 1.27)) (hide yes)))')
w('(property "Datasheet" "" (at 68.58 73.66 0) (effects (font (size 1.27 1.27)) (hide yes)))')
w('(pin "1" (uuid "%s"))' % U("flagpin/12v"))
w('(instances (project "WaterControl-PCB" (path "%s" (reference "#FLG02") (unit 1))))' % PATH)
w(')')
wire((68.58, 73.66), (73.66, 73.66))
symbol("D4", "Device:D_Zener", 76.20, 82.55, 270, "SMBJ30A", "Diode_SMD:D_SMB",
       {"Note": "TVS unidirezionale 30 V standoff / 48 V clamp: sovratensioni e inversione di polarita' (fa saltare F2)"}, pins=["1", "2"])
symbol("C6", "Device:C_Polarized", 81.28, 82.55, 0, "220uF/50V", "Capacitor_THT:CP_Radial_D10.0mm_P5.00mm",
       {"Note": "Bulk ingresso DC/DC (datasheet: KY 220uF per prova surge)"}, pins=["1", "2"])
symbol("C7", "Device:C", 86.36, 82.55, 0, "100nF/100V", "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm", pins=["1", "2"])
wire((60.96, 83.82), (63.50, 83.82), (63.50, 86.36), (88.90, 86.36), (88.90, 91.44)); junction(76.20, 86.36); junction(81.28, 86.36); junction(86.36, 86.36); junction(88.90, 88.90)
wire((88.90, 88.90), (91.44, 88.90))
power("GNDPWR", 88.90, 91.44)
w('(symbol (lib_id "power:PWR_FLAG") (at 83.82 91.44 0) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes) (uuid "%s")' % U("flag/gndpwr"))
w('(property "Reference" "#FLG03" (at 83.82 88.44 0) (effects (font (size 1.27 1.27)) (hide yes)))')
w('(property "Value" "PWR_FLAG" (at 83.82 88.44 0) (effects (font (size 1.27 1.27))))')
w('(property "Footprint" "" (at 83.82 91.44 0) (effects (font (size 1.27 1.27)) (hide yes)))')
w('(property "Datasheet" "" (at 83.82 91.44 0) (effects (font (size 1.27 1.27)) (hide yes)))')
w('(pin "1" (uuid "%s"))' % U("flagpin/gndpwr"))
w('(instances (project "WaterControl-PCB" (path "%s" (reference "#FLG03") (unit 1))))' % PATH)
w(')')
wire((83.82, 91.44), (88.90, 91.44)); junction(88.90, 91.44)
# DC/DC isolato
symbol("PS1", "WaterControl_local:TDN_5-2411WI", 104.14, 83.82, 0, "TDN 5-2411WI", "Converter_DCDC:Converter_DCDC_TRACO_TDN_5-xxxxWI_THT",
       {"Manufacturer": "Traco Power", "MPN": "TDN 5-2411WI", "Note": "9-36 Vin -> 5 V / 1 A isolati 1600 VDC. Remote aperto = acceso"}, pins=["1", "2", "4", "5", "6", "7"],
       datasheet="https://www.tracopower.com/sites/default/files/products/datasheets/tdn5wi_datasheet.pdf")
nc(91.44, 83.82); nc(116.84, 83.82)
# uscita 5 V (GND logica)
wire((116.84, 78.74), (132.08, 78.74)); junction(121.92, 78.74); junction(127.00, 78.74)
symbol("C8", "Device:C_Polarized", 121.92, 82.55, 0, "100uF/16V", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm", pins=["1", "2"])
symbol("C9", "Device:C", 127.00, 82.55, 0, "100nF", "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm", pins=["1", "2"])
wire((116.84, 88.90), (119.38, 88.90), (119.38, 86.36), (127.00, 86.36), (127.00, 88.90)); junction(121.92, 86.36); junction(127.00, 86.36)
power("GND", 127.00, 88.90)
wire((132.08, 78.74), (132.08, 73.66)); power("+5V", 132.08, 73.66)
# fori di fissaggio
for n in range(1, 5):
    ref = "H%d" % n; x = 50.80 + (n - 1) * 15.24; y = 127.00
    w('(symbol (lib_id "Mechanical:MountingHole_Pad") (at %.2f %.2f 0) (unit 1) (exclude_from_sim no) (in_bom no) (on_board yes) (dnp no) (fields_autoplaced yes) (uuid "%s")' % (x, y, U("mh/" + ref)))
    w('(property "Reference" "%s" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))))' % (ref, x + 2.54, y - 2.0))
    w('(property "Value" "M3 metallizzato" (at %.2f %.2f 0) (effects (font (size 1.27 1.27))))' % (x + 2.54, y + 1.0))
    w('(property "Footprint" "MountingHole:MountingHole_3.2mm_M3_Pad_Via" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (x, y))
    w('(property "Datasheet" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes)))' % (x, y))
    w('(pin "1" (uuid "%s"))' % U("mhpin/" + ref))
    w('(instances (project "WaterControl-PCB" (path "%s" (reference "%s") (unit 1))))' % (PATH, ref))
    w(')')
    nc(x, y + 2.54)
text("Alimentazione: 12 V DC su J1 -> F2 -> D4/C6/C7 -> PS1 DC/DC isolato 1600 VDC -> +5V (ESP32, rele, modulo RS485).", 40.00, 40.00)
text("Il 12 V alimenta anche il contatore Panda (J2 poli 4/5): il suo ritorno e' GNDPWR, che NON va unito al GND logica.", 40.00, 44.00)
text("Bilancio 5 V: ESP32-S3 Wi-Fi ~0,5 A picco + bobine K1/K2 0,16 A + RS485 0,05 A + opto < 0,8 A: entro 1 A del TDN 5.", 40.00, 48.00)
text("Con carico > 50 C ambiente il TDN 5 va derated (50% a 70 C). Il 24 V AC della valvola e' un terzo circuito separato (foglio Control).", 40.00, 52.00)
text("H1..H4: fori M3 metallizzati agli angoli della scheda (pad non collegato: unire a GND se si usano distanziali metallici a massa).", 40.00, 140.00)
pw_new = "\n".join([
    '(kicad_sch (version 20250114) (generator "eeschema") (generator_version "10.0")',
    '(uuid "%s")' % POWER_FILE_UUID, '(paper "A4")',
    '(title_block (title "WaterControl") (rev "0.1") (comment 1 "Alimentazione 12 V -> 5 V isolati") (comment 2 "Rigenerato 2026-09-08"))',
    '(lib_symbols',
    flatten("Connector", "Screw_Terminal_01x02"), flatten("Device", "Fuse"), flatten("Device", "D_Zener"), flatten("Device", "C_Polarized"), flatten("Device", "C"),
    tdn_symbol("WaterControl_local"), flatten("Mechanical", "MountingHole_Pad"),
    PWR5, PWRGND, PWRFLAG, flatten("power", "+12V"), flatten("power", "GNDPWR"),
    ')'] + out + [')'])
io.open(PROJ + "/Power.kicad_sch", "w", encoding="utf8", newline="\n").write(pw_new + "\n")
print("Power.kicad_sch rigenerato")
