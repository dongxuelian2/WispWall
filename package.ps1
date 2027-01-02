# Pack only the application, its runtime dependencies and the published examples.
param([string] $Build = 'build')
$ErrorActionPreference = 'Stop'
$bin = (Resolve-Path -LiteralPath $Build).Path
$version = (Get-Item -LiteralPath (Join-Path $bin 'WispWall.exe')).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Missing WispWall version resource' }
$dest = Join-Path $PSScriptRoot 'dist\WispWall'
$examples = Join-Path $dest 'examples'
New-Item -ItemType Directory -Force -Path $examples | Out-Null
$files = @('WispWall.exe', 'WebView2Loader.dll', 'WebView2-LICENSE.txt', 'WebView2-NOTICE.txt',
           'libwebp-COPYING.txt', 'libwebp-PATENTS.txt')
foreach ($file in $files) {
    Copy-Item -LiteralPath (Join-Path $bin $file) -Destination $dest -Force
}
if (Test-Path -LiteralPath (Join-Path $bin 'showcase.exe')) {
    $files += '三款动态预览.exe'
    Copy-Item -LiteralPath (Join-Path $bin 'showcase.exe') -Destination (Join-Path $dest '三款动态预览.exe') -Force
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'README.md') -Destination $dest -Force
$assets = @('starlight.png', 'ripple.hlsl', 'wispwall.json')
New-Item -ItemType Directory -Force -Path (Join-Path $examples 'covers') | Out-Null
$assets += 'pendulum','turbulence','elements','starlight','aurora','matrix','sunset' |
    ForEach-Object { "covers/$_.jpg" }
foreach ($file in $assets) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "examples\$file") -Destination (Join-Path $examples $file) -Force
}
$zip = Join-Path $PSScriptRoot 'dist\WispWall-win-x64.zip'
# Explicit entries keep user-added files out of the archive.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$stream = [IO.File]::Create($zip)
try {
    $archive = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($file in ($files + 'README.md' + @($assets | ForEach-Object { "examples/$_" }))) {
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, (Join-Path $dest $file), "WispWall/$file", [IO.Compression.CompressionLevel]::Optimal
            ) | Out-Null
        }
    } finally { $archive.Dispose() }
} finally { $stream.Dispose() }
$package = Get-Item -LiteralPath $zip
$digest = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash.ToLowerInvariant()
"$digest  $($package.Name)" | Set-Content -LiteralPath "$zip.sha256" -Encoding ascii
Write-Output "WispWall v$version"
Get-Item -LiteralPath $zip,"$zip.sha256" | Select-Object FullName,Length
