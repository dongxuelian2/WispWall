param(
    [Parameter(Mandatory)][string] $Reference,
    [string] $Build = 'build',
    [ValidateRange(2,120)][int] $Warmup = 5,
    [ValidateRange(2,3600)][int] $Seconds = 20,
    [ValidateRange(1,10)][int] $Repeat = 1
)
$ErrorActionPreference = 'Stop'
$dir = (Resolve-Path -LiteralPath $Build).Path
$report = Join-Path $dir ('measure-' + (Get-Date -Format yyyyMMdd-HHmmss))
New-Item -ItemType Directory -Path $report | Out-Null
$original = Get-Content -Raw -LiteralPath $Reference -Encoding utf8
if (!$original.Contains('    drawRodsAndBobs(pts);') -or !$original.Contains('  function step(now){') -or
    !$original.Contains('    updateStats(now);')) {
    throw 'This comparison requires the supplied Double Pendulum HTML.'
}
# Only count completed Canvas draws, after the page's own FPS gate. Keep its
# default targetFPS, localStorage, physics, dimensions and RAF scheduling intact.
# The probe reads this counter at phase boundaries, with no per-frame IPC.
$copy = $original.Replace('  function step(now){', '  window.__wispDraws = 0; function step(now){')
$copy = $copy.Replace('    updateStats(now);', '    updateStats(now); ++window.__wispDraws;')
Set-Content -LiteralPath (Join-Path $report 'reference.html') -Value $copy -Encoding utf8
$env:WEBVIEW2_USER_DATA_FOLDER = Join-Path $dir 'benchmark-data'
function Wait-ProbePhase([string] $File, [string] $Phase, $Process) {
    $timeout = [DateTime]::UtcNow.AddSeconds($Warmup + $Seconds + 20)
    while (!($line = Select-String -LiteralPath $File -Pattern "^$Phase " | Select-Object -First 1)) {
        if ($Process.HasExited -or [DateTime]::UtcNow -gt $timeout) { throw "Probe failed at $Phase" }
        Start-Sleep -Milliseconds 80
    }
    if ($line.Line -notmatch ' hr=00000000 ') { throw "Probe error in $File at $($line.Line)" }
}
foreach ($round in 1..$Repeat) {
    foreach ($case in @('reference.html default 100',':pendulum 60 100',':turbulence 60 100',':starlight 60 100')) {
        $name = "$round-" + $case.Replace(':','').Replace(' ','-')
        $log = Join-Path $report "$name.log"
        $saved = Join-Path $report "$name.csv"
        $probe = Start-Process (Join-Path $dir 'render_probe.exe') -WorkingDirectory $report -WindowStyle Hidden -ArgumentList "$case $Warmup $($Seconds+2) 8" -RedirectStandardOutput $log -PassThru
        Wait-ProbePhase $log 'ready' $probe
        & (Join-Path $dir 'benchmark.exe') $probe.Id $Seconds | Set-Content -LiteralPath $saved -Encoding ascii
        if ($LASTEXITCODE) { throw "Active sample failed for $name" }
        Wait-ProbePhase $log 'paused' $probe
        & (Join-Path $dir 'benchmark.exe') $probe.Id 5 | Set-Content -LiteralPath (Join-Path $report "$name-idle.csv") -Encoding ascii
        if ($LASTEXITCODE) { throw "Idle sample failed for $name" }
        $probe.WaitForExit()
        Get-Content $log
        if ($probe.ExitCode) { throw "Playback validation failed for $name" }
        Import-Csv $saved | Select-Object @{Name='case';Expression={$name}},cpu_machine_pct,private_ws_mib,gpu_3d_pct
    }
}
Write-Output $report
