# Shows the board's log from the RS-232 connector (SCI1, 115200 8N1) on a COM port, for example: .\monitor.ps1 -Port COM5
param([Parameter(Mandatory = $true)][string]$Port)
$p = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$p.Open()
try { while ($true) { $line = $p.ReadExisting(); if ($line) { Write-Host -NoNewline $line }; Start-Sleep -Milliseconds 50 } }
finally { $p.Close() }
