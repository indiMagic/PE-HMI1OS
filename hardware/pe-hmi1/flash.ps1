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

# The first erase after the program has run is often ignored by the chip (word 0 stays 0 and writing
# fails), the next one works. So: erase in one session, then erase and write in a second, then read
# the flash back and compare it with the image; up to three tries.
function Invoke-JLink($commands) {
    $s = Join-Path $here 'build\step.jlink'
    ($commands -join "`n") | Set-Content -Encoding ascii $s
    & $jlink -device $Device -if SWD -speed 1000 -autoconnect 1 -CommandFile $s | Out-Null
}
$readback = Join-Path $here 'build\readback.bin'
$want = [System.IO.File]::ReadAllBytes($image)
for ($try = 1; $try -le 3; $try++) {
    Remove-Item $readback -ErrorAction SilentlyContinue
    Invoke-JLink @('r', 'h', 'erase 0x00000000 0x003FFFFF', 'exit')
    Invoke-JLink @('r', 'h', 'erase 0x00000000 0x003FFFFF', "loadbin `"$image`" 0x00000000", 'r', 'h', "savebin `"$readback`" 0x00000000 0x$($want.Length.ToString('X'))", 'g', 'exit')
    if ((Test-Path $readback) -and [System.Linq.Enumerable]::SequenceEqual($want, [System.IO.File]::ReadAllBytes($readback))) {
        Write-Host "EmbrinOS written and verified ($($want.Length) bytes), running."
        return
    }
    Write-Host "Try $try did not verify, again."
}
throw 'The flash could not be written and verified.'

