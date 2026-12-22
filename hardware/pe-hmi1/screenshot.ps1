# Saves what the screen shows as a PNG, read from the frame buffer over J-Link: .\screenshot.ps1 [file.png]
param([string]$Out = (Join-Path $PSScriptRoot 'build\screen.png'))
. (Join-Path $PSScriptRoot 'jlink-common.ps1')
$raw = Join-Path $here 'build\screen.raw'
$addr = Invoke-JLink @('mem32 0x400E110C 1') | Where-Object { $_ -match '^400E110C = ' } | Select-Object -First 1
$fb = '0x' + ($addr -split ' = ')[1].Trim()   # GR1_FLM2: the buffer on screen
Invoke-JLink @("savebin `"$raw`" $fb 0xBB800") | Out-Null
python (Join-Path $here '..\..\tools\rgb565-png.py') $raw 800 480 $Out
