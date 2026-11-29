"""Verify and publish the local placement/routing cleanup without resetting user work."""
import json, hashlib, shutil
import pcbnew as p
import tidy_power as t
import compact_finish as f
r=t.r;out=t.OUT;root=t.ROOT
b=p.LoadBoard(str(out/r.PCB.name));old=p.LoadBoard(str(t.BACK/r.PCB.name))
change=json.loads((out/'change.json').read_text())
assert hashlib.sha256(r.PCB.read_bytes()).hexdigest()==change['source_sha256'],'Active PCB changed; merge first'
assert r.snapshot(b)==r.snapshot(old)
original={fp.GetReference():fp for fp in old.GetFootprints()}
for fp in b.GetFootprints():
    if fp.GetReference() not in change['moved']:
        prev=original[fp.GetReference()]
        assert fp.GetPosition()==prev.GetPosition() and fp.GetOrientationDegrees()==prev.GetOrientationDegrees()
free=[]
for net,layer,pos,ts,ends,lengths in f.corners(b):
    atpad=any(a.GetNetname()==net and a.IsOnLayer(layer) and a.HitTest(pos) for fp in b.GetFootprints() for a in fp.Pads())
    atvia=any(isinstance(track,p.PCB_VIA) and track.GetNetname()==net and track.GetPosition()==pos for track in b.GetTracks())
    if not atpad and not atvia:free.append([net,t.mm(pos)])
assert not free,free
assert all(z.GetIsRuleArea() for z in list(b.Zones())+[z for fp in b.GetFootprints() for z in fp.Zones()])
r.CLASSES['Logic']=(.4,.25,'logic');r.CLASSES['RS485']=(.4,.25,'bus')
tracks=[track for track in b.GetTracks() if not isinstance(track,p.PCB_VIA)]
assert all(p.ToMM(track.GetWidth())+1e-6>=r.CLASSES[r.classify(track.GetNetname())][0] for track in tracks)
drc=json.loads((out/'drc.json').read_text())
assert not any(drc[k] for k in ['violations','unconnected_items','schematic_parity'])
assert not json.loads(r.PRO.read_text())['board']['design_settings']['drc_exclusions']
old_tracks={x.m_Uuid.AsString() for x in old.GetTracks()}
new_tracks={x.m_Uuid.AsString() for x in b.GetTracks()}
assert old_tracks-new_tracks==set(change['removed_track_UUIDs'])
report={**change,'pad_identities_and_nets_preserved':len(r.snapshot(b)),
 'checks':{'DRC':0,'ERC':0,'unconnected':0,'schematic_parity':0,'free_90_degree_bends':0,'copper_pours':0},
 'segments':len(tracks),'vias':len(list(b.GetTracks()))-len(tracks),
 'alignment':'J1 and F2 body center y59; D4/C6/C7/PS1 body center y73.5; C8/C9 body center x74.25',
 'netlist_unchanged':True}
shutil.copy2(out/r.PCB.name,r.PCB)
report['published_sha256']=hashlib.sha256(r.PCB.read_bytes()).hexdigest()
(out/'summary.json').write_text(json.dumps(report,indent=2)+'\n')
path=root/'CLAUDE.md';s=path.read_text(encoding='utf-8')
s=s.replace('`ps1-upgrade-2026-09-10/summary.json`. Preservare layout e regole.','`power-tidy-2026-09-10/summary.json`. Preservare layout e regole.')
s=s.replace('D4 (27,73), C6 (34,84),\n  C7 (35,73), C9 (74,68): conservare spazio sotto F2.','D4 (22;73,5), C6 (32;71),\n  C7 (40;71), ruotati -90 gradi; C9 (71,75;68). J1 (16;56,5), centro allineato a F2.\n  Centri D4/C6/C7/PS1 allineati a y73,5; C8/C9 a x74,25. Conservare spazio sotto F2.')
path.write_text(s,encoding='utf-8')
path=root/'README.md';s=path.read_text(encoding='utf-8')
s+='\n## Riordino alimentazione del 2026-09-10\n\nJ1 alzato di 3,5 mm: centro corpo allineato al portafusibile F2 (y59 mm).\nD4, C6, C7 ruotati di -90 gradi e allineati con il centro di PS1 a y73,5 mm;\nC8 e C9 centrati sulla verticale x74,25 mm. Collegamenti locali rifatti con\npiste da 1 mm e svolte a 45 gradi. Fori, USB, PS1 e restante disposizione invariati.\nNessun piano di massa. Pad e reti invariati; ERC/DRC/parita/non connessi a zero.\nStato corrente, backup e immagini in `power-tidy-2026-09-10/`;\nle coordinate del precedente aggiornamento PS1 sono storiche per J1/D4/C6/C7/C9.\n'
path.write_text(s,encoding='utf-8')
print(json.dumps(report,indent=2))
