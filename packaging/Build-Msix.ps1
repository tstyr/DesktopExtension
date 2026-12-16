param(
    [string]$Publisher,
    [string]$Binary = (Join-Path $PSScriptRoot '..\work\vs2022\Release\DesktopExtension.exe'),
    [string]$Output = (Join-Path $PSScriptRoot '..\outputs\DesktopExtension-0.1.0-alpha.1-test-x64.msix')
)
$ErrorActionPreference = 'Stop'
$stage = Join-Path $PSScriptRoot '..\work\msix-stage'
$assets = Join-Path $stage 'Assets'
New-Item -ItemType Directory -Path $assets -Force | Out-Null
Copy-Item -LiteralPath $Binary -Destination (Join-Path $stage 'DesktopExtension.exe') -Force
$manifestPath = Join-Path $stage 'AppxManifest.xml'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'AppxManifest.xml') -Destination $manifestPath -Force
if ($Publisher) {
    $manifest = [xml](Get-Content -LiteralPath $manifestPath -Raw -Encoding utf8)
    $manifest.DocumentElement.Identity.SetAttribute('Publisher', $Publisher)
    $manifest.Save($manifestPath)
}
Add-Type -AssemblyName System.Drawing
foreach ($item in @( @{Name='StoreLogo';Size=50}, @{Name='Square44';Size=44}, @{Name='Square150';Size=150} )) {
    $size = $item.Size
    $bitmap = [Drawing.Bitmap]::new($size, $size)
    $graphics = [Drawing.Graphics]::FromImage($bitmap)
    $paint = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(164,191,255))
    try {
        $graphics.Clear([Drawing.Color]::FromArgb(21,25,36))
        $graphics.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $graphics.FillEllipse($paint, [single]($size*.17), [single]($size*.30), [single]($size*.35), [single]($size*.35))
        $graphics.FillEllipse($paint, [single]($size*.48), [single]($size*.30), [single]($size*.35), [single]($size*.35))
        $graphics.FillRectangle($paint, [single]($size*.34), [single]($size*.30), [single]($size*.32), [single]($size*.35))
        $bitmap.Save((Join-Path $assets ($item.Name + '.png')), [Drawing.Imaging.ImageFormat]::Png)
    } finally { $graphics.Dispose(); $paint.Dispose(); $bitmap.Dispose() }
}
$kit = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin\10.0.26100.0\x64\makeappx.exe'
& $kit pack /d $stage /p $Output /o
if ($LASTEXITCODE -ne 0) { throw "MakeAppx failed with $LASTEXITCODE" }

