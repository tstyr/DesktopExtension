param(
    [Parameter(Mandatory)][string]$Path
)

$ErrorActionPreference = 'Stop'
$culture = [Globalization.CultureInfo]::InvariantCulture
function Get-Percentile([double[]]$Values, [double]$Rank) {
    if (!$Values.Count) { return $null }
    $ordered = @($Values | Sort-Object)
    return $ordered[[Math]::Max(0, [int][Math]::Ceiling($ordered.Count * $Rank) - 1)]
}

$frames = $null
$reports = 0
foreach ($line in Get-Content -LiteralPath $Path -Encoding utf8) {
    $marker = $line.IndexOf('CapsuleTrace,', [StringComparison]::Ordinal)
    if ($marker -lt 0) { continue }
    $fields = $line.Substring($marker).Split(',')
    switch ($fields[1]) {
        'start' {
            $started = [long]$fields[2]
            $frames = [Collections.Generic.List[object]]::new()
        }
        'frame' {
            if ($null -eq $frames) { continue }
            $frames.Add([pscustomobject]@{
                Elapsed = [double]::Parse($fields[2], $culture)
                Layout = [double]::Parse($fields[3], $culture)
                Surface = [double]::Parse($fields[4], $culture)
                Paint = [double]::Parse($fields[5], $culture)
            })
        }
        'end' {
            if ($null -eq $frames -or $frames.Count -ne [int]$fields[5]) {
                $frames = $null
                continue
            }
            $intervals = @(for ($i = 1; $i -lt $frames.Count; $i++) {
                [Math]::Round($frames[$i].Elapsed - $frames[$i - 1].Elapsed, 3)
            })
            [pscustomobject]@{
                StartUptimeMs = $started
                EndUptimeMs = [long]$fields[2]
                Status = $fields[3]
                Surface = if ($fields.Count -gt 6) { $fields[6] } else { 'capsule' }
                Updates = [int]$fields[4]
                Samples = $frames.Count
                FirstUpdateMs = if ($frames.Count) { $frames[0].Elapsed }
                IntervalP50Ms = Get-Percentile $intervals .50
                IntervalP95Ms = Get-Percentile $intervals .95
                IntervalP99Ms = Get-Percentile $intervals .99
                IntervalMaxMs = Get-Percentile $intervals 1
                LayoutP95Ms = Get-Percentile @($frames | ForEach-Object Layout) .95
                SurfaceP95Ms = Get-Percentile @($frames | ForEach-Object Surface) .95
                PaintP95Ms = Get-Percentile @($frames | ForEach-Object Paint) .95
            }
            $reports++
            $frames = $null
        }
    }
}
if (!$reports) { throw 'No complete capsule traces in the selected log.' }
