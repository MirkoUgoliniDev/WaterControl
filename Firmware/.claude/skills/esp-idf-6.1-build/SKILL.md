---
name: esp-idf-6.1-build
description: Build e validazione del firmware WaterControl con ESP-IDF 6.1.x (target esp32s3): attivazione ambiente, idf.py build, test host, controllo dimensione slot. Usare prima di ogni flash o commit.
---

# Skill: ESP-IDF 6.1 Build

## Scopo
Questa skill è dedicata alla build, cleanup e validazione del firmware compatibile con ESP-IDF 6.1.x e target ESP32-S3.

## Workflow consigliato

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

## Controlli specifici 6.1
- verificare che il target sia `esp32s3`
- verificare che i componenti custom siano visibili dal sistema CMake
- verificare che `sdkconfig` sia coerente con il target e il toolchain installato

## Errori comuni in 6.1
- `target` non aggiornato al valore corretto
- dipendenze custom non trovate dopo `fullclean`
- Kconfig incoerente con il progetto ESP32-S3

## Output atteso
- build completata con zero errori
- ELF generato in `build/`
- monitor operativo per validare runtime e log
