"""Export FreeCAD object/color pairs to colored STEP, VRML and FCStd."""
import re
import Part
def export_model(doc,items,stem):
    Part.export([o for o,c in items],str(stem.with_suffix('.step')))
    # Attach AP214 surface colors to each exported solid, including the printed letters.
    step=stem.with_suffix('.step').read_text()
    breps=re.findall(r'#(\d+) = MANIFOLD_SOLID_BREP',step)
    colors=[color for obj,color in items for solid in obj.Shape.Solids]
    assert len(breps)==len(colors),(len(breps),len(colors))
    context=re.search(r'#(\d+) = \( GEOMETRIC_REPRESENTATION_CONTEXT',step)[1]
    last=max(map(int,re.findall(r'#(\d+)\s*=',step)));entities=[]
    def entity(s):
        nonlocal last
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
