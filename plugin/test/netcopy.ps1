# A light copy of the game for nettest.ps1: its own program files, qb.pre and saves, everything else in data and Movies by junction from -From.
#   pwsh plugin\test\netcopy.ps1 -From C:\Games\MTX\Test -To C:\Games\MTX\Net-A -QbPre C:\Games\MTX\data_ORIGINAL\pre\qb.pre
# Never run Better MTX's uninstall in it with console songs behind the junction: it would take the original's.
param([Parameter(Mandatory)][string]$From, [Parameter(Mandatory)][string]$To, [Parameter(Mandatory)][string]$QbPre, [string]$Save = 'C:\Games\MTX\Test\Save', [string[]]$Own = @(),
      [string]$Setup = (Join-Path $PSScriptRoot '..\build\Release\BetterMTX-Setup.exe'), [string]$Asi = (Join-Path $PSScriptRoot '..\build\Release\BetterMTX.asi'))
$ErrorActionPreference = 'Stop'
$new = -not (Test-Path $To)
if ($new) {
    New-Item -ItemType Directory $To, "$To\data", "$To\data\pre" | Out-Null
    Get-ChildItem $From -File | Where-Object { $_.Name -match '^(MTX\.exe|binkw32\.dll|SDL3\.dll|winmm\.dll|config\.cfg|BetterMTX\.ini|MTXMototraxWidescreenFix\.(asi|ini))$' } | Copy-Item -Destination $To
    Copy-Item $Save "$To\Save" -Recurse
    New-Item -ItemType Junction "$To\Movies" -Target ((Get-Item "$From\Movies").FullName) | Out-Null
    foreach ($o in $Own) { Copy-Item "$From\data\$o" "$To\data\$o" -Recurse }   # -Own images: setup writes its logo there
    Get-ChildItem "$From\data" -Directory | Where-Object { $_.Name -ne 'pre' -and $_.Name -notin $Own } | ForEach-Object { New-Item -ItemType Junction "$To\data\$($_.Name)" -Target $_.FullName | Out-Null }
    Get-ChildItem "$From\data" -File | Copy-Item -Destination "$To\data"
    Get-ChildItem "$From\data\pre" -File | Where-Object Name -notlike 'qb.pre*' | Copy-Item -Destination "$To\data\pre"
}
# the scripts patched afresh by the setup just built, as a player's would be
Get-ChildItem "$To\data\pre\qb.pre*", "$To\*.mtxe-backup" -ErrorAction SilentlyContinue | Remove-Item -Force
Copy-Item $QbPre "$To\data\pre\qb.pre"
Copy-Item $Asi "$To\BetterMTX.asi" -Force
Push-Location (Split-Path $Setup)
try { & $Setup install $To /quiet /noreg /noshortcuts } finally { Pop-Location }
"$To : qb.pre $((Get-FileHash "$To\data\pre\qb.pre").Hash.Substring(0, 8)), asi $((Get-FileHash "$To\BetterMTX.asi").Hash.Substring(0, 16))"
