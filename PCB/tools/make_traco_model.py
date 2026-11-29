"""FreeCAD model and colored KiCad VRML; mechanical dimensions from supplied drawing.
Run with FreeCAD bundled Python. Upper fillet and label are visual approximations.
"""
from pathlib import Path
import json, math, re
import FreeCAD as A
import Part
ROOT=Path(__file__).resolve().parent.parent
OUT=ROOT/'traco-3d-2026-09-11';OUT.mkdir(exist_ok=True)
DEST=OUT/'TRACO -TEL 8-2411WI';DEST.mkdir(exist_ok=True)
V=A.Vector
doc=A.newDocument('TEL_8_2411WI')
items=[]
def add(name,shape,color):
    assert shape.isValid(),name
    obj=doc.addObject('PartDesign::Feature',name);obj.Shape=shape
    items.append((obj,color));return obj
# Coordinate system matches the existing footprint without an offset or scale.
base=Part.makeBox(13.7,23.8,.5,V(-1.77,-20.8,0))
add('Insulating_base',base,(.07,.075,.08))
case=Part.makeBox(13.7,23.8,7.5,V(-1.77,-20.8,.5))
vertical=[e for e in case.Edges if e.BoundBox.ZLength>7.4]
case=case.makeFillet(2.0,vertical)
upper=[e for e in case.Edges if all(abs(v.Point.z-8)<1e-6 for v in e.Vertexes)]
case=case.makeFillet(2.0,upper)
add('Metal_case_radius_2_visual',case,(.70,.69,.64))
pinpos={'1':(0,0),'7':(0,-15.24),'8':(0,-17.78),'9':(10.16,-17.78),'10':(10.16,-15.24),'16':(10.16,0)}
for num,(x,y) in pinpos.items():add('Pin_'+num,Part.makeCylinder(.25,4.0,V(x,y,-3.8)),(.72,.74,.77))
# Photo-inspired magenta label. Keep the actual TEL model and its electrical ratings.
label=Part.makeBox(8.2,18.2,.005,V(.98,-18,8.001))
label=label.makeFillet(.9,[e for e in label.Edges if e.BoundBox.ZLength>.0049])
add('Printed_label',label,(.64,.065,.26))
def text_shape(text,height,cy,color,font='arial.ttf'):
    glyphs=Part.makeWireString(text,'C:/Windows/Fonts/',font,height)
    solids=[]
    for wires in glyphs:
        if not wires:continue
        face=Part.makeFace(wires,'Part::FaceMakerBullseye')
        solids.append(face.extrude(V(0,0,.005)))
    shape=Part.makeCompound(solids)
    bb=shape.BoundBox
    shape.translate(V(-(bb.XMin+bb.XMax)/2,cy-(bb.YMin+bb.YMax)/2,8.008))
    shape.rotate(V(0,0,0),V(0,0,1),-90)
    shape.translate(V(5.08,-8.9,0))
    add('Print_'+text.replace(' ','_').replace('-','_').replace('/','_'),shape,color)
text_shape('TRACO',2.0,2.45,(.97,.97,.95),'arialbd.ttf')
text_shape('POWER',1.9,.35,(.97,.97,.95),'arialbd.ttf')
text_shape('IN 9-36V  OUT 5V / 1.6A',.65,-1.5,(.97,.97,.95))
text_shape('TEL 8-2411WI',1.0,-2.8,(.97,.97,.95),'arialbd.ttf')
doc.recompute()
stem=DEST/'TEL_8-2411WI'
Part.export([o for o,c in items],str(stem.with_suffix('.step')))
# Attach AP214 surface colors to each exported solid, including the printed letters.
step=stem.with_suffix('.step').read_text()
breps=re.findall(r'#(\d+) = MANIFOLD_SOLID_BREP',step)
colors=[color for obj,color in items for solid in obj.Shape.Solids]
assert len(breps)==len(colors),(len(breps),len(colors))
context=re.search(r'#(\d+) = \( GEOMETRIC_REPRESENTATION_CONTEXT',step)[1]
last=max(map(int,re.findall(r'#(\d+)\s*=',step)));entities=[]
def entity(s):
    global last
    last+=1;entities.append('#%d = %s;'%(last,s));return last
styled=[]
for brep,color in zip(breps,colors):
    rgb=entity("COLOUR_RGB('',%s)"%','.join(map(str,color)))
    fill=entity("FILL_AREA_STYLE_COLOUR('',#%d)"%rgb)
    area=entity("FILL_AREA_STYLE('',(#%d))"%fill)
    surf=entity('SURFACE_STYLE_FILL_AREA(#%d)'%area)
    side=entity("SURFACE_SIDE_STYLE('',(#%d))"%surf)
    usage=entity('SURFACE_STYLE_USAGE(.BOTH.,#%d)'%side)
    style=entity('PRESENTATION_STYLE_ASSIGNMENT((#%d))'%usage)
    styled.append(entity("STYLED_ITEM('',(#%d),#%s)"%(style,brep)))
entity("MECHANICAL_DESIGN_GEOMETRIC_PRESENTATION_REPRESENTATION('',(%s),#%s)"%(','.join('#'+str(n) for n in styled),context))
step=step.replace('ENDSEC;\nEND-ISO-10303-21;', '\n'.join(entities)+'\nENDSEC;\nEND-ISO-10303-21;')
stem.with_suffix('.step').write_text(step)
doc.saveAs(str(stem.with_suffix('.FCStd')))
# KiCad's VRML unit is 0.1 inch = 2.54 mm. Triangles include text holes.
w=['#VRML V2.0 utf8','# Parametric visual reconstruction; dimensions in KiCad VRML units (2.54 mm).']
for obj,color in items:
    verts,faces=obj.Shape.tessellate(.025)
    pts=',\n'.join('%.7f %.7f %.7f'%(v.x/2.54,v.y/2.54,v.z/2.54) for v in verts)
    idx=',\n'.join('%d,%d,%d,-1'%tuple(face) for face in faces)
    w.append('Shape { appearance Appearance { material Material { diffuseColor %s specularColor 0.35 0.35 0.35 shininess 0.35 } } geometry IndexedFaceSet { solid FALSE coord Coordinate { point [\n%s\n] } coordIndex [\n%s\n] } }'%(' '.join(map(str,color)),pts,idx))
stem.with_suffix('.wrl').write_text('\n'.join(w))
report={'body_mm':[23.8,13.7,8.0],'lead_diameter_mm':.5,'lead_extension_mm':3.8,'lead_row_spacing_mm':10.16,'pin_positions_model_mm':pinpos,'top_edge_radius_visual_mm':2.0,'printed_decoration_max_z_mm':8.013,'model_type':'Parametric visual reconstruction, not manufacturer CAD. Fillet and magenta label appearance approximated from user photo of a different TEN model; actual TEL dimensions and ratings retained.','files':['TEL_8-2411WI.step','TEL_8-2411WI.wrl','TEL_8-2411WI.FCStd','model-info.json','README.txt']}
(DEST/'model-info.json').write_text(json.dumps(report,indent=2))
(DEST/'README.txt').write_text('TRACO TEL 8-2411WI - ricostruzione parametrica per KiCad\nCorpo nominale 23,8 x 13,7 x 8,0 mm; terminali diametro 0,5 mm, sporgenza 3,8 mm.\nRaccordi R2 mm indicativi, richiesti dall utente, e grafica fucsia approssimati dalla foto di un TEN fornita dall utente.\nConservate quote e dati elettrici del TEL 8-2411WI. Non e CAD ufficiale del costruttore.\nSTEP: geometria e colori per CAD meccanico. WRL: colori e scritte per KiCad. FCStd: sorgente FreeCAD.\nOrigine pin 1; nessuna traslazione/rotazione/scala aggiuntiva nel footprint attuale.\n')
print(json.dumps(report,indent=2))
