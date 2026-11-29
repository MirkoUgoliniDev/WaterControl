---
name: esp-idf-build
description: Build, pulizia e validazione del firmware WaterControl ESP-IDF (esp32s3). Usare per compilare, interpretare errori CMake/compilazione o quando la cache di build e' sospetta.
---

# Skill: ESP-IDF Build

## Scopo
Questa skill aiuta a compilare, pulire e validare correttamente un progetto ESP-IDF con target ESP32-S3.

## Workflow raccomandato

Ambiente ESP-IDF 6.1 (EIM) in PowerShell:

```powershell
. "C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1"
idf.py build
```

Test host (cmd, dalla root del repo; `--asan` per AddressSanitizer):

```cmd
tests\host\run.cmd
```

Il target `esp32s3` e' gia' configurato: `set-target` rigenera `sdkconfig`
(git-ignored, derivato da `sdkconfig.defaults`) e non serve per ogni build.
`idf.py fullclean` solo se la cache di build e' sospetta (componenti non
trovati, Kconfig incoerente). Nel riepilogo verificare il margine dello slot
applicativo da 4 MiB (`0x400000`).

Se serve flash + monitor:

```bash
idf.py -p COM<X> flash monitor
```

## Controlli
- Verificare che `CONFIG_IDF_TARGET` sia `esp32s3`.
- Conoscere le dipendenze in `main/CMakeLists.txt`.
- Controllare eventuali `component not found` o errori CMake.

## Errori comuni
- target errato (`esp32` invece di `esp32s3`)
- componenti mancanti nella build cache
- configurazioni SDK non coerenti con la piattaforma

## Output atteso
- build riuscito
- file ELF generato nel folder `build/`
- eventuale monitor attivo e log utile per debug
