# VirusTotal scan of a release: the zip and our own binaries inside it, each on its own. Needs VirusTotal's own tool, vt-cli:
#   winget install VirusTotal.vt-cli
#   pwsh tools\vt_scan.ps1 -SetKey                               asks for the API key once and keeps it encrypted for this Windows user
#   pwsh tools\vt_scan.ps1 release\BetterMTX-1.6.1.zip           looks up what VirusTotal already knows (sends hashes only)
#   pwsh tools\vt_scan.ps1 release\BetterMTX-1.6.1.zip -Upload   uploads what it doesn't know yet, waits, and reports
# Uploaded files are shared with the antivirus vendors and stay on VirusTotal. Free key: 4 requests a minute, 500 a day.
# Exit code: 0 nothing flagged, 1 something flagged, 2 not finished or failed.
param([string]$Zip, [switch]$Upload, [switch]$SetKey, [string[]]$Inside = @('BetterMTX-Setup.exe', 'BetterMTX.asi', 'BetterMTX-at3.dll'), [int]$WaitMinutes = 15)
$ErrorActionPreference = 'Stop'
$keyFile = "$env:LOCALAPPDATA\BetterMTX-dev\virustotal.key"   # outside the repo
if ($SetKey) {
    $k = Read-Host 'VirusTotal API key (virustotal.com > your name > API key)' -AsSecureString
    New-Item -ItemType Directory -Force (Split-Path $keyFile) | Out-Null
    ConvertFrom-SecureString $k | Set-Content $keyFile
    "kept in $keyFile"
    exit 0
}
if (-not $Zip) { throw 'which zip?' }
if (-not (Test-Path $keyFile)) { "no key yet: run  pwsh tools\vt_scan.ps1 -SetKey"; exit 2 }
$env:VTCLI_APIKEY = [Net.NetworkCredential]::new('', (Get-Content $keyFile | ConvertTo-SecureString)).Password   # this process only
$vt = (Get-Command vt -ErrorAction Ignore).Source ?? "$env:LOCALAPPDATA\Microsoft\WinGet\Links\vt.exe"
if (-not (Test-Path $vt)) { 'vt-cli is missing: winget install VirusTotal.vt-cli'; exit 2 }

$script:last = [DateTime]::MinValue
function Invoke-Vt([string[]]$Words) {
    $wait = 15.5 - ([DateTime]::Now - $script:last).TotalSeconds   # 4 a minute
    if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
    $script:last = [DateTime]::Now
    $out = (& $vt @Words --silent 2>&1 | Out-String).Trim()
    if ($out -notmatch '^\[' -and $out -match 'not found') { return $null }
    if ($LASTEXITCODE -or $out -match '^(error|Quota|Wrong API)') { throw "vt $($Words[0]): $out" }
    $out
}
function Get-VtJson([string]$What, [string]$Id) { $o = Invoke-Vt $What, $Id, '--format', 'json'; if ($o) { @($o | ConvertFrom-Json)[0] } }
$work = Join-Path ([IO.Path]::GetTempPath()) "vt_$([guid]::NewGuid().ToString('N'))"
Expand-Archive $Zip $work
try {
    $files = @(Get-Item $Zip) + @($Inside | ForEach-Object { Get-ChildItem $work -Recurse -File -Filter $_ })
    $todo = foreach ($f in $files) {
        $sha = (Get-FileHash $f.FullName).Hash.ToLower()
        $known = Get-VtJson file $sha
        $id = $null
        if (-not $known.last_analysis_date) {
            if ($Upload) { "uploading $($f.Name)" | Out-Host; $id = ((Invoke-Vt 'scan', 'file', $f.FullName) -split '\s+')[-1] }   # "path id"
        }
        [pscustomobject]@{ Name = $f.Name; Sha = $sha; Data = $known; Analysis = $id }
    }
    $flagged = 0; $open = 0
    $until = [DateTime]::Now.AddMinutes($WaitMinutes)
    foreach ($t in $todo) {
        while ($t.Analysis -and [DateTime]::Now -lt $until) {
            if ((Get-VtJson analysis $t.Analysis).status -eq 'completed') { $t.Analysis = $null; $t.Data = Get-VtJson file $t.Sha }
        }
        "`n$($t.Name)`n  $($t.Sha)"
        $a = $t.Data
        if ($t.Analysis) { "  still being scanned: run this again later"; ++$open; continue }
        if (-not $a.last_analysis_date) { "  not known to VirusTotal (-Upload sends it)"; ++$open; continue }
        $s = $a.last_analysis_stats
        $bad = $s.malicious + $s.suspicious
        $flagged += $bad
        "  flagged by $bad of $($bad + $s.undetected + $s.harmless), scanned $([DateTimeOffset]::FromUnixTimeSeconds($a.last_analysis_date).LocalDateTime.ToString('yyyy-MM-dd HH:mm'))"
        foreach ($e in $a.last_analysis_results.PSObject.Properties.Value) {
            if ($e.category -in 'malicious', 'suspicious') { "    $($e.engine_name): $($e.result)" }
        }
        $late = @($a.last_analysis_results.PSObject.Properties.Value | Where-Object { $_.category -in 'timeout', 'confirmed-timeout', 'failure' } | ForEach-Object engine_name)
        if ($late) { "  gave no answer (not the same as clean): $($late -join ', ')" }
        "  https://www.virustotal.com/gui/file/$($t.Sha)"
    }
    exit $(if ($flagged) { 1 } elseif ($open) { 2 } else { 0 })
} finally { Remove-Item $work -Recurse -Force -ErrorAction Ignore }
