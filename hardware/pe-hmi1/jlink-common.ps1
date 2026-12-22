# Shared by the PE-HMI1 J-Link scripts: finds JLink.exe and runs a list of J-Link commands.
$ErrorActionPreference = 'Stop'
$Device = 'R7FS7G27H2A01CBD'
$here = $PSScriptRoot
$elf = Join-Path $here 'build\release\embrinos.elf'

$jlink = (Get-Command JLink.exe -ErrorAction SilentlyContinue).Source
if (-not $jlink) { $jlink = Get-ChildItem 'C:\Program Files\SEGGER', 'C:\Program Files (x86)\SEGGER' -Filter JLink.exe -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
if (-not $jlink) { throw 'JLink.exe not found: install the SEGGER J-Link software pack first.' }

function Invoke-JLink([string[]]$commands) {
    $script = Join-Path $here 'build\cmd.jlink'
    New-Item -ItemType Directory -Force (Split-Path $script) | Out-Null
    (@('connect') + $commands + @('g', 'exit')) -join "`n" | Set-Content -Encoding ascii $script
    $out = & $jlink -device $Device -if SWD -speed 4000 -autoconnect 1 -CommandFile $script
    if ($out -match 'Cannot connect to target') { throw 'J-Link cannot reach the board: is it switched on?' }
    return $out
}

# The address of a symbol of the running image.
function Get-Symbol([string]$name) {
    $line = & arm-none-eabi-nm $elf | Where-Object { $_ -match " $name$" } | Select-Object -First 1
    if (-not $line) { throw "Symbol $name not found in $elf" }
    return '0x' + $line.Split(' ')[0]
}

# The board's log, kept in RAM (no serial cable needed).
function Get-BoardLog {
    $used = Get-Symbol 'ring_used'
    $file = Join-Path $here 'build\ring.bin'
    Invoke-JLink @("savebin `"$file`" $used 0x804") | Out-Null
    $b = [IO.File]::ReadAllBytes($file)
    $n = [BitConverter]::ToUInt32($b, 0)
    $text = [Text.Encoding]::ASCII.GetString($b, 4, [Math]::Min($n, 2048))
    if ($n -gt 2048) { $cut = $n % 2048; $text = $text.Substring($cut) + $text.Substring(0, $cut) }
    return $text
}
