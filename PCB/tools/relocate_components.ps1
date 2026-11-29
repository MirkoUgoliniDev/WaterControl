$ErrorActionPreference = 'Stop'
$source = [IO.Path]::GetFullPath('C:\Lavori\PCB\CustomComponents')
$destination = [IO.Path]::GetFullPath('C:\Lavori\PCB\Kikad\CustomComponents')
if ($source -ne 'C:\Lavori\PCB\CustomComponents' -or $destination -ne 'C:\Lavori\PCB\Kikad\CustomComponents') { throw 'Percorsi inattesi' }
if (!(Test-Path -LiteralPath $source -PathType Container) -or (Test-Path -LiteralPath $destination)) { throw 'Sorgente assente o destinazione esistente' }
$backup = 'C:\Lavori\PCB\WaterControl-PCB\relocation-2026-09-10'
New-Item -ItemType Directory -Path $backup -Force | Out-Null
$manifest = @(Get-ChildItem -LiteralPath $source -Recurse -File -Force | ForEach-Object { [PSCustomObject]@{ Relative = $_.FullName.Substring($source.Length+1); Length=$_.Length; Hash=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash } })
$manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$backup\manifest-before.json"
New-Item -ItemType Directory -Path 'C:\Lavori\PCB\Kikad' -Force | Out-Null
Move-Item -LiteralPath $source -Destination $destination
foreach ($entry in $manifest) {
 $target = Join-Path $destination $entry.Relative
 if (!(Test-Path -LiteralPath $target) -or (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $entry.Hash) { throw "Verifica fallita: $target" }
}
Write-Output "Spostati e verificati SHA256: $($manifest.Count) file"
$roots = @($destination,'C:\Lavori\PCB\WaterControl-PCB','C:\Users\mirko\AppData\Roaming\kicad')
$extensions = @('.md','.py','.json','.kicad_pro','.kicad_pcb','.kicad_sch','.kicad_mod','.kicad_sym','.toml','.ps1','.txt')
$changed=@()
foreach ($scanRoot in $roots) {
 foreach ($file in Get-ChildItem -LiteralPath $scanRoot -Recurse -File -Force) {
  if ($file.FullName -match '[\\/](relocation-2026-09-10|before|archive|audit-20260909|\.git)[\\/]' -or $file.Name -match '\.before-' -or $file.Name -eq 'relocate_components.ps1') { continue }
  if ($file.Extension -notin $extensions -and $file.Name -notin @('sym-lib-table','fp-lib-table')) { continue }
  $bytes=[IO.File]::ReadAllBytes($file.FullName)
  $content=[Text.Encoding]::UTF8.GetString($bytes)
  $updated=$content.Replace('C:/Lavori/PCB/CustomComponents','C:/Lavori/PCB/Kikad/CustomComponents').Replace('C:\\Lavori\\PCB\\CustomComponents','C:\\Lavori\\PCB\\Kikad\\CustomComponents').Replace('C:\Lavori\PCB\CustomComponents','C:\Lavori\PCB\Kikad\CustomComponents')
  if ($updated -cne $content) {
   $index=$changed.Count
   [IO.File]::WriteAllBytes("$backup\original-$index",$bytes)
   [IO.File]::WriteAllText($file.FullName,$updated,[Text.UTF8Encoding]::new($false))
   $changed += [PSCustomObject]@{File=$file.FullName;Backup="original-$index"}
  }
 }
}
$changed | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath "$backup\updated-files.json"
$changed | ForEach-Object {Write-Output $_.File}
Write-Output "Aggiornati $($changed.Count) file. Sorgente precedente presente: $(Test-Path -LiteralPath $source)"
