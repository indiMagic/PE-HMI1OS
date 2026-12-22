# Puts .kpod files on the "J-Link drive": a FAT image in the board's SDRAM that the Menu opens like a
# memory stick (Menu > J-Link drive). Default: every file in user\kpod.  .\load-drive.ps1 [files...]
param([string[]]$Files)
. (Join-Path $PSScriptRoot 'jlink-common.ps1')
if (-not $Files) { $Files = Get-ChildItem (Join-Path $here '..\..\user\kpod') -Filter *.kpod | ForEach-Object FullName }
if (-not $Files) { throw 'No .kpod files: build the Pods first.' }
$img = Join-Path $here 'build\jlink-drive.bin'
python (Join-Path $here '..\..\tools\make-fat.py') $img @Files
if ($LASTEXITCODE -ne 0) { throw 'The drive image was not made.' }
Invoke-JLink @("loadbin `"$img`" 0x90600000") | Out-Null   # POD_BIG_ADDR in src/memmap.h
Write-Host 'Loaded. On the board: Menu > J-Link drive > choose a file > Install.'
