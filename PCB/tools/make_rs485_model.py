"""Photo-based visual reconstruction of Waveshare TTL TO RS485 (C), SKU 27479.
Official overall dimensions preserved; small component sizes and positions approximate.
Run with the FreeCAD bundled Python. Does not change symbols, pads or routing.
"""
from pathlib import Path
import json
import FreeCAD as A
import Part
from cad_model_export import export_model
ROOT=Path(__file__).resolve().parent.parent
DEST=(ROOT/'Waveshare_TTL_TO_RS485_C.3dshapes' if (ROOT/'Waveshare_TTL_TO_RS485_C.pretty').exists() else ROOT/'rs485-3d-2026-09-11/model')
DEST.mkdir(parents=True,exist_ok=True)
V=A.Vector;doc=A.newDocument('Waveshare_TTL_TO_RS485_C');items=[]
BLACK=(.025,.03,.035);IC=(.055,.058,.062);TIN=(.67,.69,.72);GOLD=(.77,.56,.18);WHITE=(.91,.92,.87);CERAMIC=(.48,.33,.17)
def add(name,shape,col):
    assert shape.isValid(),name
    obj=doc.addObject('PartDesign::Feature',name);obj.Shape=shape;items.append((obj,col));return obj
def box(l,w,h,x,y,z):return Part.makeBox(l,w,h,V(x-l/2,y-w/2,z))
def xy(px,py):return ((px-479)/15,-(py-201)/15)
contacts=[(-21.4,y) for y in [5.08,0,-5.08]]+[(21.4,y) for y in [3.81,1.27,-1.27,-3.81]]
substrate=box(42.8,15.2,1.2,0,0,0)
notches=[]
for x,y in contacts:
    cx=x+(.65 if x<0 else -.65)
    cut=Part.makeCylinder(.85,1.4,V(cx,y,-.1));notches.append(cut);substrate=substrate.cut(cut)
add('FR4_substrate',substrate,(.19,.23,.12))
mask=box(42.8,15.2,.02,0,0,1.2)
bottom=box(42.8,15.2,.015,0,0,-.0)
for cut in notches:mask=mask.cut(cut);bottom=bottom.cut(cut)
add('Black_soldermask',mask,BLACK);add('Bottom_mask',bottom,BLACK)
for i,((x,y),cut) in enumerate(zip(contacts,notches)):
    cx=x+(.65 if x<0 else -.65)
    pad=box(2.45,1.85,.025,x+(1.225 if x<0 else -1.225),y,1.2).cut(cut)
    sleeve=Part.makeCylinder(.90,1.20,V(cx,y,0)).cut(cut).common(box(42.8,15.2,1.25,0,0,0))
    add('Gold_contact_%d'%i,Part.makeCompound([pad,sleeve]),GOLD)
def silk_line(name,a,b,width=.1,z=1.226,col=WHITE):
    vec=V(b[0]-a[0],b[1]-a[1],0);normal=V(-vec.y,vec.x,0);normal.normalize();normal.multiply(width/2)
    a=V(a[0],a[1],z);b=V(b[0],b[1],z)
    wire=Part.makePolygon([a+normal,b+normal,b-normal,a-normal,a+normal]);add(name,Part.Face(wire).extrude(V(0,0,.007)),col)
def text(name,s,height,x,y,z=1.235,angle=0,col=WHITE):
    glyphs=Part.makeWireString(s,'C:/Windows/Fonts/','arialbd.ttf',height);solids=[]
    for wires in glyphs:
        if wires:solids.append(Part.makeFace(wires,'Part::FaceMakerBullseye').extrude(V(0,0,.008)))
    sh=Part.makeCompound(solids);bb=sh.BoundBox;sh.translate(V(-(bb.XMin+bb.XMax)/2,-(bb.YMin+bb.YMax)/2,0));sh.rotate(V(0,0,0),V(0,0,1),angle);sh.translate(V(x,y,z));add(name,sh,col)
def outline(name,l,w,x,y,angle=0):
    rim=box(l,w,.008,x,y,1.229).cut(box(l-.12,w-.12,.02,x,y,1.225))
    if angle:rim.rotate(V(x,y,0),V(0,0,1),angle)
    add(name,rim,WHITE)
def smd(name,px,py,l=1.8,w=.85,h=.55,angle=0,col=IC):
    x,y=xy(px,py);body=box(l*.70,w,h,x,y,1.27)
    # The moulded packages have softened edges rather than perfect sharp boxes.
    if col==IC:
        edges=[e for e in body.Edges if all(abs(v.Point.z-(1.27+h))<1e-6 for v in e.Vertexes)]
        body=body.makeFillet(.06,edges)
    ends=[box(l*.20,w+.05,h+.03,x+sign*l*.40,y,1.25) for sign in [-1,1]]
    if angle:
        for sh in [body]+ends:sh.rotate(V(x,y,0),V(0,0,1),angle)
    add(name,body,col);add(name+'_ends',Part.makeCompound(ends),TIN)
    outline(name+'_silk',l+.36,w+.32,x,y,angle)
def chip(name,px,py,l,w,h=1.1,pins=4,pitch=1.27):
    x,y=xy(px,py);body=box(l,w,h,x,y,1.32)
    add(name,body,IC);leads=[]
    for sign in [-1,1]:
        for k in range(pins):
            py=y+(k-(pins-1)/2)*pitch
            leads += [box(.55,.38,.16,x+sign*(l/2+.55),py,1.24),box(.18,.38,.40,x+sign*(l/2+.29),py,1.30),box(.45,.38,.16,x+sign*(l/2+.12),py,1.60)]
    add(name+'_pins',Part.makeCompound(leads),TIN)
    add(name+'_pin1',Part.makeCylinder(.16,.008,V(x-l/2+.45,y+w/2-.45,1.32+h)),(.27,.28,.29))
    return x,y,1.32+h
# Components placed by proportional measurements of official-dimensions.jpg.
x,y,z=chip('RS485_transceiver',400,131,3.75,4.7,pins=4)
text('Transceiver_mark','SP3485',.55,x-.45,y,z+.01,90,(.39,.40,.38))
x,y,z=chip('Digital_isolator',525,131,3.6,4.7,pins=4)
# The close-up does not resolve this IC's exact code; omit invented laser markings.
x,y,z=chip('Logic_IC',415,201,1.8,2.35,.75,pins=3,pitch=.65)
chip('Power_driver',621,260,2.25,2.9,1.0,pins=3,pitch=.95)
# Transformer fixes the maximum height at the documented 4.75 mm.
tx,ty=2.9,-3.8
transformer=box(7.3,7.1,3.39,tx,ty,1.35)
top=[e for e in transformer.Edges if all(abs(v.Point.z-4.74)<1e-6 for v in e.Vertexes)]
transformer=transformer.makeFillet(.15,top)
add('Isolation_transformer',transformer,IC)
term=[box(.9,.65,.3,tx+s*3.92,ty+dy,1.25) for s in [-1,1] for dy in [-2.55,0,2.55]]
add('Transformer_terminals',Part.makeCompound(term),TIN)
# Thin markings are recessed slightly to respect total height.
text('Transformer_VPT','VPT',.8,tx,ty-1.75,4.742,180)
text('Transformer_code','8588-02A',.72,tx,ty+.05,4.742,180)
text('Transformer_lot','2151',.65,tx,ty+1.75,4.742,180)
ring=Part.makeCylinder(.36,.008,V(tx-2.9,ty-2.65,4.742)).cut(Part.makeCylinder(.25,.02,V(tx-2.9,ty-2.65,4.738)))
add('Transformer_mould_circle',ring,(.14,.15,.15))
for i,(px,py,l,w,ang,col) in enumerate([
 (241,136,2.1,1.0,90,IC),(273,134,2.0,.8,90,IC),(298,134,1.8,.8,90,IC),(321,133,1.8,.8,90,CERAMIC),
 (297,173,3.15,1.3,0,IC),(297,204,3.15,1.3,0,IC),(297,239,3.15,1.3,0,IC),
 (244,208,3.8,1.8,90,(.79,.80,.72)),(242,286,1.8,.9,90,IC),
 (344,187,2.1,1.0,90,CERAMIC),(366,187,2.1,1.0,90,CERAMIC),
 (344,242,2.1,.9,90,IC),(367,242,2.1,.9,90,IC),(322,285,1.7,.8,90,IC),
 (344,285,2.0,.9,90,IC),(367,285,1.8,.8,90,CERAMIC),
 (417,257,2.5,1.2,0,IC),(417,293,2.5,1.2,0,IC),
 (454,130,2.0,.8,90,IC),(492,185,2.2,.9,0,CERAMIC),(564,185,2.2,.9,0,CERAMIC),
 (686,103,2.4,.9,0,IC),(686,129,2.4,.9,0,IC),(686,160,2.4,.9,0,IC),
 (686,192,2.0,.8,0,IC),(719,185,2.3,.9,90,IC),(741,185,2.3,.9,90,IC),
 (682,232,2.3,1.15,90,IC),(682,285,2.3,1.15,90,IC),(706,227,1.2,.65,0,CERAMIC),
 (736,237,2,.9,90,IC),(736,265,2.0,.85,0,IC),(708,290,1.1,.6,0,CERAMIC),(630,297,2.0,.9,0,CERAMIC),
 (272,100,1.6,.65,0,IC),(302,100,1.8,.7,0,CERAMIC),(358,99,1.6,.65,0,IC),
]):smd('SMD_%02d'%i,px,py,l,w,angle=ang,col=col)
# Three indicator LEDs and the red upright diode at the TTL end.
for name,py,col in [('RX_LED',104,(.20,.52,.20)),('TX_LED',145,(.18,.48,.19)),('POWER_LED',186,(.65,.12,.09))]:
    smd(name,633,py,2.5,1.15,.6,col=(.81,.83,.74))
    x,y=xy(642,py);add(name+'_lens',box(.6,.7,.14,x,y,1.85),col)
# Cylindrical glass MELF diode with metal end caps, as visible at the upper right.
dx,dy=xy(735,123)
glass=Part.makeCylinder(.42,1.9,V(dx,dy-.95,1.68),V(0,1,0))
add('Red_glass_diode',glass,(.68,.06,.025))
caps=[Part.makeCylinder(.44,.45,V(dx,dy+a,1.68),V(0,1,0)) for a in [-1.4,.95]]
add('Diode_endcaps',Part.makeCompound(caps),TIN)
band=Part.makeCylinder(.427,.16,V(dx,dy+.64,1.68),V(0,1,0));add('Diode_cathode_band',band,(.11,.12,.12))
outline('Diode_silk',1.2,3.15,dx,dy)
# Readable markings from the photograph; no guessed small IC/resistor part numbers.
for name,mark,px,py,angle in [('R_LED_R','102',686,103,0),('R_LED_T','201',686,129,0),('R_LED_P','202',686,160,0),('Left_upper','2',241,136,90),('Left_lower','2',242,286,90),('R_top','121',272,100,0)]:
    x,y=xy(px,py);text('Mark_'+name,mark,.40,x,y,1.83,angle)
for i,py in enumerate([173,204,239]):
    x,y=xy(297,py);add('Protection_diode_band_%d'%i,box(.16,1.12,.012,x-1.0,y,1.825),(.24,.25,.26))
x,y=xy(244,101);text('Silk_NC','NC',.55,x,y)
for name,s,px,py in [('PE','PE',206,147),('Bminus','B-',206,221),('Aplus','A+',206,297),('GND','G',781,98),('RXD','R',781,116),('TXD','T',781,292),('VCC','V',781,307),('RX','R',592,106),('TX','T',592,145),('Power','P',592,186)]:
    x,y=xy(px,py);text('Silk_'+name,s,.70,x,y)
for i,(a,b) in enumerate([((-17.5,-7.35),(-17.5,7.35)),((18,-7.35),(18,7.35)),((-17.5,7.35),(18,7.35)),((-17.5,-7.35),(18,-7.35))]):silk_line('Border_%d'%i,a,b,.08)
doc.recompute();stem=DEST/'Waveshare_TTL_TO_RS485_C'
export_model(doc,items,stem)
bb=Part.makeCompound([o.Shape for o,c in items]).BoundBox
assert abs(bb.XLength-42.8)<.001 and abs(bb.YLength-15.2)<.001 and abs(bb.ZMax-4.75)<.001,(bb.XLength,bb.YLength,bb.ZMax)
report={'model':'Waveshare TTL TO RS485 (C)','overall_mm':[42.8,15.2,4.75],'pcb_thickness_estimated_mm':1.2,'contacts':7,'visual_components':len(items),'type':'Photo-based reconstruction, not manufacturer CAD. Small component positions, packages and markings approximate.','sources':['verification/official-dimensions.jpg','verification/official-back.jpg'],'footprint_and_routing_changed':False}
(DEST/'model-info.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
