# Sends developer console commands to the running board over J-Link, for example:
#   .\console.ps1 'tap 400 240'      .\console.ps1 'down 10 10'      .\console.ps1 'up'
param([Parameter(Mandatory = $true)][string]$Text)
. (Join-Path $PSScriptRoot 'jlink-common.ps1')
$buf = Get-Symbol 'dev_console'
$len = Get-Symbol 'dev_console_len'
$bytes = [Text.Encoding]::ASCII.GetBytes("`n" + $Text + "`n")
if ($bytes.Length -gt 256) { throw 'At most 255 characters at a time.' }
$file = Join-Path $here 'build\console.bin'
[IO.File]::WriteAllBytes($file, $bytes)
Invoke-JLink @("loadbin `"$file`" $buf", "w4 $len $($bytes.Length)") | Out-Null
