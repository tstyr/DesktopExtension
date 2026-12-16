param(
    [Parameter(Mandatory)][string]$Alpha2,
    [Parameter(Mandatory)][string]$Alpha3,
    [Parameter(Mandatory)][string]$Video,
    [ValidateSet('alpha2','alpha3')][string[]]$Versions=@('alpha2','alpha3'),
    [ValidateSet('idle','h264')][string[]]$Conditions=@('idle','h264'),
    [int]$Warmup=15,
    [int]$Seconds=120,
    [string]$Destination=(Join-Path $PSScriptRoot '..\work\alpha3-perf')
)
$ErrorActionPreference='Stop'
$binaries=@{
    alpha2=(Resolve-Path -LiteralPath $Alpha2).Path
    alpha3=(Resolve-Path -LiteralPath $Alpha3).Path
}
$videoPath=(Resolve-Path -LiteralPath $Video).Path
$destinationPath=(New-Item -ItemType Directory -Path $Destination -Force).FullName
$log=Join-Path $env:LOCALAPPDATA 'DesktopExtension\diagnostics.log'
if(Get-Process DesktopExtension -ErrorAction SilentlyContinue){throw 'Close the existing instance before measuring.'}

foreach($condition in $Conditions){
    foreach($version in $Versions){
        $exe=$binaries[$version]
        $scenario="$version-$condition"
        $previous=if(Test-Path -LiteralPath $log){@(Get-Content -LiteralPath $log -Encoding utf8).Count}else{0}
        $app=$null
        try {
            $arguments=if($condition -eq 'h264'){@('--video',('"'+$videoPath+'"'))}else{@()}
            if($arguments.Count){
                $app=Start-Process -FilePath $exe -ArgumentList $arguments -PassThru
            }else{
                $app=Start-Process -FilePath $exe -PassThru
            }
            Start-Sleep -Seconds 3
            $restore=Start-Process -FilePath $exe -ArgumentList '--restore-windows' -Wait -PassThru -WindowStyle Hidden
            if($restore.ExitCode -ne 0){throw 'Taskbar recovery command failed.'}
            & (Join-Path $PSScriptRoot 'Measure.ps1') -Scenario $scenario -Warmup $Warmup -Seconds $Seconds -Destination $destinationPath
            if($app.HasExited){throw 'The application exited during measurement.'}
        } finally {
            if($app -and !$app.HasExited){
                Start-Process -FilePath $exe -ArgumentList '--exit' -Wait -WindowStyle Hidden
                $app.WaitForExit(6000) | Out-Null
            }
            Start-Process -FilePath $exe -ArgumentList '--restore-windows' -Wait -WindowStyle Hidden
            Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $previous |
                Where-Object {$_ -match 'Capsule settled|Wallpaper|input ready|Taskbar|DWM public backdrop|Glass|Display |GSMTC|Dock'} |
                Set-Content -LiteralPath (Join-Path $destinationPath ($scenario+'-runtime.log')) -Encoding utf8
        }
    }
}
