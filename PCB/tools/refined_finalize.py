"""Finish documentation, intentional cable-hole exception, and geometry audit."""
import json,re,sys,math
import pcbnew as p
import compact_finish as f
import refined_layout as layout
r=layout.r

def finalize():
    b=p.LoadBoard(str(r.PCB));before=r.snapshot(b)
    for t in list(b.GetTracks()):
        if t.GetNetname().startswith('unconnected-(H'):b.RemoveNative(t)
    r.save_board(r.PCB,b)
    # This hole is intentionally within the ESP32 daughterboard outline. Keep the
    # normal NPTH/courtyard rule for every other object; exclude only this UUID pair.
    h=next(fp for fp in b.GetFootprints() if fp.GetReference()=='H6')
    pad=next(iter(h.Pads()));u1=next(fp for fp in b.GetFootprints() if fp.GetReference()=='U1')
    entry=f'npth_inside_courtyard|{pad.GetPosition().x}|{pad.GetPosition().y}|{pad.m_Uuid.AsString()}|{u1.m_Uuid.AsString()}'
    marker=p.PCB_MARKER.DeserializeFromString(entry);assert marker.SerializeToString()==entry
    reason='Intentional 4 mm cable passage below removable ESP32 RF connector, explicitly requested by Mirko 2026-09-10. No copper or header pads intersect the drill.'
    doc=json.loads(r.PRO.read_text());ex=doc['board']['design_settings']['drc_exclusions']
    if not any(e[0]==entry for e in ex if isinstance(e,list)):ex.append([entry,reason])
    r.PRO.write_text(json.dumps(doc,indent=2)+'\n')
    # The generic courtyard rule does not govern the NPTH-inside-footprint check.
    dru=r.PCB.with_suffix('.kicad_dru');s=dru.read_text()
    s=s.split('\n# User-requested cable hole')[0].rstrip()+'\n'
    dru.write_text(s)
    (r.OUT/'mechanical-exception.json').write_text(json.dumps({'entry':entry,'reason':reason,'scope':'H6 NPTH pad / U1 courtyard only','source':'https://raw.githubusercontent.com/KiCad/kicad-source-mirror/10.0/pcbnew/pcb_marker.cpp'},indent=2)+'\n')
    assert r.snapshot(b)==before
    print('Removed redundant mounting-hole tracks; documented only H6/U1 intentional overlap')

if __name__=='__main__':finalize()
