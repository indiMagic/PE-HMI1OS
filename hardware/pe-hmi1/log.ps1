# Shows the board's log from its RAM over J-Link (no serial cable needed): .\log.ps1
. (Join-Path $PSScriptRoot 'jlink-common.ps1')
Get-BoardLog
