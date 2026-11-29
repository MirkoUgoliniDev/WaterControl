raise SystemExit("Migrazione una tantum gia applicata: non rieseguire; backup in verification-2026-09-10/before")
from pathlib import Path
import re, shutil, uuid, json, sys
sys.path.insert(0,'tools')
from netparse import parse,kid,kids
root=Path.cwd(); out=root/'verification-2026-09-10'; out.mkdir(exist_ok=True); backup=out/'before'; backup.mkdir(exist_ok=True)
for name in ['MCU.kicad_sch','WaterControl-PCB.kicad_pcb','WaterControl-PCB.kicad_pro','README.md','sym-lib-table']:
 shutil.copy2(root/name,backup/name)
def blocks(s):
 depth=0; quote=False; escape=False; start=0
 for i,c in enumerate(s):
  if quote:
   if escape: escape=False
   elif c=='\\': escape=True
   elif c=='"': quote=False
  elif c=='"': quote=True
  elif c=='(':
   depth+=1
   if depth==2:start=i
  elif c==')':
   if depth==2:yield start,i+1,s[start:i+1]
   depth-=1
lib='Waveshare_ESP32-S3-DEV-KIT-N16R8-U'; src=Path('C:/Lavori/PCB/KiCad-CustomComponents/WAWESHARE/ESP32-S3-DEV-KIT-N16R8-U')
s=(root/'MCU.kicad_sch').read_text(); newlib=next(b for a,z,b in blocks((src/(lib+'.kicad_sym')).read_text()) if parse(b)[0]=='symbol')
for a,z,b in reversed(list(blocks(s))):
 n=parse(b); kind=n[0]
 if kind=='lib_symbols':
  for aa,zz,bb in reversed(list(blocks(b))):
   if parse(bb)[1].startswith('ESP32_S3_N16R8:'): b=b[:aa]+newlib.replace('"'+lib+'"','"'+lib+':'+lib+'"',1)+b[zz:]
   elif parse(bb)[1]=='Device:LED':b=b[:aa]+b[zz:]
 elif kind=='symbol':
  props={p[1]:p[2] for p in kids(n,'property')}; ref=props.get('Reference')
  if ref in ['D3','R5','#PWR115']: b=''
  elif ref=='U1':
   b=b.replace('ESP32_S3_N16R8:ESP32_S3_N16R8',lib+':'+lib).replace('"ESP32_S3_N16R8"','"Waveshare ESP32-S3-DEV-KIT-N16R8-U"').replace('Homotix','Waveshare').replace('HMTESP32S3','ESP32-S3-DEV-KIT-N16R8-U').replace('https://www.homotix.it/vendita/moduli-wi-fi/scheda-esp32-s3-n16r8','https://docs.waveshare.com/ESP32-S3-DEV-KIT-N8R8').replace('(at 116.84','(at 127.00')
  elif float(kid(n,'at')[1])>=129.54:
   b=re.sub(r'\(at ([\d.]+) ',lambda m:'(at %.2f '%(float(m[1])+20.32),b)
 elif kind=='wire':
  xy=kids(kid(n,'pts'),'xy')
  if all(float(p[2])==83.82 for p in xy) or [(float(p[1]),float(p[2])) for p in xy]==[(72.39,83.82),(72.39,86.36)]:b=''
  else:b=re.sub(r'\(xy (129\.54|134\.62) ',lambda m:'(xy %.2f '%(float(m[1])+20.32),b)
 elif kind=='no_connect':b=b.replace('(at 129.54 ','(at 149.86 ')
 elif kind=='text':
  if 'Mappa pin' in b:b=re.sub(r'\(text "[^"]*"','(text "GPIO5: K1 | GPIO6: K2 | GPIO7/8: feedback aperta/non aperta\\\\nGPIO17/18: RS485 UART2 | GPIO15: provisioning"',b).replace('(at 140.00 150.00','(at 40.00 145.00')
  elif 'IO4: LED' in b:b=re.sub(r'\(text "[^"]*"','(text "Stato: LED RGB WS2812B onboard su GPIO38 (pad 32); driver firmware dedicato.\\\\nGPIO4 libero. GPIO35/36/37 riservati PSRAM; GPIO19/20 e GPIO43/44 condivisi USB.\\\\nSW1: provisioning attivo basso, pull-up 10k + 100nF."',b)
 s=s[:a]+b+s[z:]
s=s.rstrip()[:-1]+'(no_connect (at 104.14 83.82) (uuid "'+str(uuid.uuid4())+'"))\n)\n'
(root/'MCU.kicad_sch').write_text(s)
# Explicit project tables avoid dependence on user global registrations.
libs=set(re.findall(r'\(lib_id "([^:"]+):',''.join(p.read_text() for p in root.glob('*.kicad_sch'))))
entries=[]
for name in sorted(libs):
 if name==lib:path=(src/(lib+'.kicad_sym')).as_posix()
 elif name=='WaterControl_local':path='${KIPRJMOD}/WaterControl_local.kicad_sym'
 elif name=='Waveshare_TTL_TO_RS485_C':path='C:/Lavori/PCB/KiCad-CustomComponents/WAWESHARE/TTL-To-RS485/'+name+'.kicad_sym'
 else:path='C:/Program Files/KiCad/10.0/share/kicad/symbols/'+name+'.kicad_sym'
 entries.append(f'(lib (name "{name}")(type "KiCad")(uri "{path}")(options "")(descr ""))')
(root/'sym-lib-table').write_text('(sym_lib_table (version 7)\n'+'\n'.join(entries)+'\n)\n')
import pcbnew
board=pcbnew.LoadBoard(str(root/'WaterControl-PCB.kicad_pcb'))
entries=[]
for name in sorted({str(f.GetFPID().GetLibNickname()) for f in board.GetFootprints()}-{ 'ESP32_S3_N16R8'}|{lib}):
 path=Path('C:/Program Files/KiCad/10.0/share/kicad/footprints')/(name+'.pretty')
 if name==lib:path=src/(name+'.pretty')
 elif not path.exists():path=next(Path('C:/Lavori/PCB/KiCad-CustomComponents').glob('**/'+name+'.pretty'))
 entries.append(f'(lib (name "{name}")(type "KiCad")(uri "{path.as_posix()}")(options "")(descr ""))')
(root/'fp-lib-table').write_text('(fp_lib_table (version 7)\n'+'\n'.join(entries)+'\n)\n')
p=root/'WaterControl-PCB.kicad_pro'; d=json.loads(p.read_text());d['text_variables']['WAVESHARE_ESP32_S3_LIB']=src.as_posix();p.write_text(json.dumps(d,indent=2)+'\n')
print('Schema e librerie aggiornati')

