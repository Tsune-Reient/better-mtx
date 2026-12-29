# Two hidden copies of the game in a LAN game with each other, both on this PC (test option net: their traffic stays on 127.0.0.1).
# As bgtest.ps1: off every screen, silent, never the focus, closed by themselves.
#   pwsh plugin\test\nettest.ps1 [-HostGame ...\Net-A] [-JoinGame ...\Net-B] [-Quit 90] [-HostDo 48S/50p] [-JoinDo ...] [-HostExtra netlog] [-Level _sx]
# Times in -HostDo and -JoinDo are seconds since that copy's own start; the joining copy starts -Gap seconds later.
param([string]$HostGame = 'C:\Games\MTX\Net-A', [string]$JoinGame = 'C:\Games\MTX\Net-B', [int]$Quit = 90, [int]$Gap = 8, [int]$Start = 12,
      [string]$Level = '', [string]$HostDo = '', [string]$JoinDo = '', [string]$HostExtra = '', [string]$JoinExtra = '')

. (Join-Path $PSScriptRoot 'hidden.ps1')
foreach ($g in $HostGame, $JoinGame) { if (-not (Test-Path (Join-Path $g 'MTX.exe'))) { throw "No MTX.exe in $g" } }
if (Get-Process MTX -ErrorAction SilentlyContinue | Where-Object { $_.Threads.Count -gt 0 }) { 'The game is running: no test.'; return }
function Start-Copy([string]$Game, [int]$Seconds, [string]$Do, [string]$Extra) {
    $env:BMTX_TEST = "net,quit=$Seconds,start=$Start,do=$Do" + $(if ($Extra) { ",$Extra" })
    try { Start-Hidden (Join-Path $Game 'MTX.exe') $Game } finally { Remove-Item Env:BMTX_TEST }
}
$a = Start-Copy $HostGame $Quit ("18!mtxe_test_net_host$Level" + $(if ($HostDo) { "/$HostDo" })) $HostExtra
Start-Sleep $Gap
$b = Start-Copy $JoinGame ($Quit - $Gap) ('26!mtxe_test_net_join' + $(if ($JoinDo) { "/$JoinDo" })) $JoinExtra
$end = (Get-Date).AddSeconds($Quit + 20)
while ((Get-Date) -lt $end -and !($a.HasExited -and $b.HasExited)) { Start-Sleep 1 }
foreach ($p in $a, $b) { if (!$p.HasExited) { "Still running, ended: $($p.Id)"; Stop-Process -Id $p.Id -Force } }
foreach ($g in $HostGame, $JoinGame) { "== $g"; Select-String (Join-Path $g 'BetterMTX-test.log') -Pattern 'net test|ERROR|crash|discord|test do' | ForEach-Object Line }
