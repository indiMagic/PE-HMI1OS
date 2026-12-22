<#
 Loads EmbrinOS into the PE-HMI1's internal code flash with SEGGER J-Link (J-Link Lite on J12, board
 power OFF while plugging it, then power on).

 The board's flash holds Renesas's demo. This script first saves the whole 4 MB code flash and the
 64 KB data flash to ..\..\..\PE-HMI1-board-backup (if no backup is there yet), and it writes only
 when you pass -Yes. Without -Yes it only makes the backup and says what it would do.

   .\flash.ps1 [-Build] [-Yes] [-Device R7FS7G27H2A01CBD]
#>
param([switch]$Build, [switch]$Yes, [string]$Device = 'R7FS7G27H2A01CBD')

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$backup = Join-Path $here '..\..\..\PE-HMI1-board-backup'
$image = Join-Path $here 'build\release\embrinos.bin'

$jlink = (Get-Command JLink.exe -ErrorAction SilentlyContinue).Source
if (-not $jlink) { $jlink = Get-ChildItem 'C:\Program Files\SEGGER', 'C:\Program Files (x86)\SEGGER' -Filter JLink.exe -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
if (-not $jlink) { throw 'JLink.exe not found: install the SEGGER J-Link software pack first.' }

if ($Build) {
    Push-Location $here
    cmake --preset release
    cmake --build --preset release
    Pop-Location
}

New-Item -ItemType Directory -Force $backup | Out-Null
$codeBackup = Join-Path $backup 'code-flash-4MB.bin'
if (-not (Test-Path $codeBackup)) {
    $s = Join-Path $backup 'backup.jlink'
    "r`nh`nsavebin `"$codeBackup`" 0x00000000 0x400000`nsavebin `"$(Join-Path $backup 'data-flash-64KB.bin')`" 0x40100000 0x10000`nexit" | Set-Content -Encoding ascii $s
    & $jlink -device $Device -if SWD -speed 4000 -autoconnect 1 -CommandFile $s
    if (-not (Test-Path $codeBackup)) { throw 'The backup was not made; nothing was written.' }
    Write-Host "Backup saved in $backup"
}
if (-not $Yes) {
    Write-Host 'Backup is in place. Add -Yes to erase the code flash and write EmbrinOS.'
    return
}
if (-not (Test-Path $image)) { throw "No image: run with -Build first ($image)." }
$s = Join-Path $here 'build\flash.jlink'
"r`nh`nerase 0x00000000 0x00100000`nloadbin `"$image`" 0x00000000`nr`ng`nexit" | Set-Content -Encoding ascii $s
& $jlink -device $Device -if SWD -speed 4000 -autoconnect 1 -CommandFile $s
