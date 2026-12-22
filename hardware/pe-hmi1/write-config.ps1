# Writes embrin.cfg to the board over J-Link, over the older of its two copies, so that one good copy
# always remains (CFG-04). It takes effect at the next restart.  .\write-config.ps1 [-File x.cfg] [-Restart]
param([string]$File = (Join-Path $PSScriptRoot 'embrin.cfg'), [switch]$Restart)
. (Join-Path $PSScriptRoot 'jlink-common.ps1')
$copies = Join-Path $here 'build\cfg-copies.bin'
Invoke-JLink @("savebin `"$copies`" 0x905E0000 0x10000") | Out-Null   # CONFIG_COPY_ADDR: the mirror of both copies
$b = [IO.File]::ReadAllBytes($copies)
$seq = @(0, 0)
foreach ($i in 0, 1) {
    $o = $i * 0x8000
    if ([BitConverter]::ToUInt32($b, $o) -eq 0x47464345) { $seq[$i] = [BitConverter]::ToUInt32($b, $o + 4) }
}
$target = if ($seq[0] -le $seq[1]) { 0 } else { 1 }
$next = [Math]::Max($seq[0], $seq[1]) + 1
$record = Join-Path $here 'build\cfg-record.bin'
python (Join-Path $here '..\..\tools\make-config.py') $File $record $next
if ($LASTEXITCODE -ne 0) { throw 'The config record was not made.' }
$r = [IO.File]::ReadAllBytes($record)
$box = New-Object byte[] (16 + $r.Length)
[BitConverter]::GetBytes([uint32]0x4C474643).CopyTo($box, 0)
[BitConverter]::GetBytes([uint32]$target).CopyTo($box, 4)
[BitConverter]::GetBytes([uint32]$r.Length).CopyTo($box, 8)
$r.CopyTo($box, 16)
$boxFile = Join-Path $here 'build\cfg-mailbox.bin'
[IO.File]::WriteAllBytes($boxFile, $box)
# The record first, then the magic word, so the board never sees half a mailbox.
$body = Join-Path $here 'build\cfg-body.bin'
[IO.File]::WriteAllBytes($body, [byte[]]$box[4..($box.Length - 1)])
Invoke-JLink @("loadbin `"$body`" 0x90FF0004", 'w4 0x90FF0000 0x4C474643') | Out-Null
Start-Sleep -Seconds 2
$log = Get-BoardLog
$line = ($log -split "`r?`n") | Where-Object { $_ -match 'embrin.cfg from J-Link' } | Select-Object -Last 1
if (-not $line) { throw 'The board did not take the file (it must be on Home, not in a Pod or the Menu).' }
Write-Host $line
if ($line -notmatch 'written;') { throw 'The board refused the file.' }
if ($Restart) { Invoke-JLink @('r', 'g') | Out-Null; Write-Host 'Board restarted.' }
