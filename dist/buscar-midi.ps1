# Lista las entradas MIDI que ve MAME y devuelve la del controlador (MPK/MPC/Akai) o la primera.
$lines = & "$PSScriptRoot\mpc3000.exe" -listmidi 2>$null
$inputs = @(); $inSection = $false
foreach ($l in $lines) {
    if ($l -match 'MIDI input ports')  { $inSection = $true;  continue }
    if ($l -match 'MIDI output ports') { $inSection = $false; continue }
    if ($inSection -and $l.Trim()) { $inputs += ($l.Trim() -replace '\s*\(default\)$', '') }
}
$pick = $inputs | Where-Object { $_ -match 'MPK|MPC|Akai|APC|LPD' } | Select-Object -First 1
if (-not $pick) { $pick = $inputs | Where-Object { $_ -notmatch 'Microsoft|Network|loopMIDI' } | Select-Object -First 1 }
if ($pick) { $pick }
