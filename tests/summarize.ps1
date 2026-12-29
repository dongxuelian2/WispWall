param([Parameter(Mandatory)][string] $Report)
$ErrorActionPreference='Stop'
$dir = (Resolve-Path -LiteralPath $Report).Path
function Read-Phase([string[]] $Log,[string] $Phase) {
    $line = $Log | Where-Object { $_.StartsWith("$Phase ") } | Select-Object -First 1
    if ($line -notmatch 'hr=00000000 time=([0-9.]+) frames=(\d+) dropped=(\d+)') {
        throw "Missing successful phase $Phase"
    }
    return @{time=[double]$Matches[1]; frames=[long]$Matches[2]; dropped=[long]$Matches[3]}
}
$rows = foreach ($file in Get-ChildItem -LiteralPath $dir -Filter '*.log' -File) {
    if ($file.BaseName -notmatch '^(\d+)-(.+)$') { continue }
    $round = [int]$Matches[1]
    $name = $Matches[2]
    $log = Get-Content -LiteralPath $file.FullName
    $start = Read-Phase $log ready
    $active = Read-Phase $log active
    $paused = Read-Phase $log paused
    $idle = Read-Phase $log sleep
    $resumed = Read-Phase $log resumed
    if ($paused.frames -ne $idle.frames -or $paused.time -ne $idle.time -or $resumed.time -le $idle.time) {
        throw "Playback failure in $name"
    }
    $path = Join-Path $dir $file.BaseName
    $sample = Import-Csv -LiteralPath "$path.csv"
    $sleep = Import-Csv -LiteralPath "$path-idle.csv"
    $values = [ordered]@{
        round = $round
        scene = $name
        fps = [math]::Round(($active.frames-$start.frames)/($active.time-$start.time),3)
        missed = $active.dropped-$start.dropped
        paused_frames = $idle.frames-$paused.frames
    }
    foreach ($column in $sample.PSObject.Properties.Name) {
        if ($column -eq 'pid') {continue}
        $values[$column] = $sample.$column
        $values["idle_$column"] = $sleep.$column
    }
    [pscustomobject]$values
}
if (!$rows) { throw 'No samples found' }
$rows | Export-Csv -LiteralPath (Join-Path $dir 'results.csv') -Encoding utf8
$rows | Group-Object scene | ForEach-Object {
    $entry = [ordered]@{scene=$_.Name; runs=$_.Count}
    foreach ($metric in 'fps','cpu_machine_pct','private_ws_mib','gpu_3d_pct','gpu_dedicated_mib','idle_cpu_machine_pct','idle_gpu_3d_pct','dwm_gpu_3d_pct') {
        $numbers = @($_.Group | Where-Object { $_.$metric -ne 'NA' } | ForEach-Object { [double]$_.$metric } | Sort-Object)
        $n = $numbers.Count
        $entry[$metric] = if ($n) { ($numbers[[math]::Floor(($n-1)/2)] + $numbers[[math]::Floor($n/2)])/2 } else { 'NA' }
    }
    [pscustomobject]$entry
}
