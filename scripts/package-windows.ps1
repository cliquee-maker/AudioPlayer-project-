#Requires -Version 7.0
[CmdletBinding()]
param(
    [string] $BuildDir = 'build',
    [string] $OutputDir = 'dist',
    [string] $Tag = ''
)

$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDir).Path
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
function Get-CMakeValue([string] $Key) {
    $line = $cache | Where-Object { $_ -match "^${Key}:[^=]+=" } | Select-Object -First 1
    if (-not $line) { throw "Missing $Key in CMakeCache.txt" }
    return $line.Split('=', 2)[1]
}

$version = Get-CMakeValue 'CMAKE_PROJECT_VERSION'
$manifest = Get-Content -Raw -LiteralPath "$PSScriptRoot/../vcpkg.json" | ConvertFrom-Json
if ($version -notmatch '^\d+\.\d+\.\d+$' -or $version -ne $manifest.version) {
    throw "Version mismatch: CMake $version, vcpkg $($manifest.version)"
}
if ($Tag -and $Tag -cne "v$version") { throw "Expected tag v$version, got $Tag" }
if ((Get-CMakeValue 'CMAKE_BUILD_TYPE') -ne 'Release' -or
    (Get-CMakeValue 'VCPKG_TARGET_TRIPLET') -ne 'x64-windows') {
    throw 'Configure a Release build with the x64-windows triplet.'
}

$deploy = Get-CMakeValue 'AUDIOPLAYER_WINDEPLOYQT'
$packages = Join-Path (Get-CMakeValue 'VCPKG_INSTALLED_DIR') 'x64-windows'
if (!$env:VCToolsRedistDir) { throw 'Run this script in Developer PowerShell for Visual Studio.' }
$crt = Get-ChildItem -LiteralPath "$env:VCToolsRedistDir/x64" -Directory -Filter 'Microsoft.VC*.CRT' |
    Sort-Object Name -Descending | Select-Object -First 1
if (!$crt) { throw 'The redistributable x64 MSVC runtime is missing.' }

# Use a new staging folder. Never package the build tree or local music.
$dist = (New-Item -ItemType Directory -Force -Path $OutputDir).FullName
$stage = Join-Path $build ('package-' + [guid]::NewGuid().ToString('N'))
$app = Join-Path $stage 'LocalAudioPlayer'
$archive = Join-Path $dist "LocalAudioPlayer-$version-Windows-x64.zip"
try {
    New-Item -ItemType Directory -Path "$app/assets/music", "$app/licenses" | Out-Null
    Copy-Item -LiteralPath "$build/app.exe" -Destination "$app/LocalAudioPlayer.exe"
    & $deploy --release --no-translations --no-compiler-runtime --no-opengl-sw `
        --exclude-plugins 'qsqlmimer,qsqlodbc,qsqlpsql' --dir $app "$app/LocalAudioPlayer.exe"
    if ($LASTEXITCODE -ne 0) { throw "windeployqt exited with $LASTEXITCODE" }
    Copy-Item -LiteralPath "$packages/bin/tag.dll", "$packages/bin/z.dll" -Destination $app
    Get-ChildItem -LiteralPath $crt.FullName -File -Filter '*.dll' |
        Where-Object Name -Match '^(msvcp140|vcruntime140|concrt140)' |
        Copy-Item -Destination $app
    Set-Content -LiteralPath "$app/qt.conf" -Encoding ascii -Value '[Paths]', 'Prefix=.', 'Plugins=.'
    Set-Content -LiteralPath "$app/README.txt" -Encoding utf8BOM -Value @"
Local Audio Rhythmic Player $version (Windows x64)
Распакуйте архив целиком и запустите LocalAudioPlayer.exe.
Ctrl+O открывает трек. Чтобы выбрать папку, откройте меню «Плейлист».
Эквалайзер находится в меню «Сервис». Оставьте библиотеки рядом с программой.

Qt 6.8.3 (LGPL v3), FFmpeg 7.1 (LGPL v2.1 or later), TagLib, zlib, nlohmann/json, utfcpp.
Microsoft Visual C++ runtime and DirectX components. See licenses/ for notices.
https://download.qt.io/archive/qt/6.8/6.8.3/submodules/
https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz
https://github.com/taglib/taglib
"@

    foreach ($lib in 'nlohmann-json','utfcpp','taglib','zlib') {
        Copy-Item -LiteralPath "$packages/share/$lib/copyright" -Destination "$app/licenses/$lib.txt"
    }
    # Match the license texts to the Qt/FFmpeg versions in this workflow.
    $qt = 'https://raw.githubusercontent.com/qt/qtbase/v6.8.3/LICENSES'
    $ffmpeg = 'https://raw.githubusercontent.com/FFmpeg/FFmpeg/n7.1'
    $notices = @(
        @("$qt/LGPL-3.0-only.txt", 'DA7EABB7BAFDF7D3AE5E9F223AA5BDC1EECE45AC569DC21B3B037520B4464768'),
        @("$qt/GPL-3.0-only.txt", '8CEB4B9EE5ADEDDE47B31E975C1D90C73AD27B6B165A1DCD80C7C545EB65B903'),
        @("$ffmpeg/LICENSE.md", 'CB48BF09A11F5FB576CDDB0431C8F5ED0A60157A9EC942ADFFC13907CBE083F2'),
        @("$ffmpeg/COPYING.LGPLv2.1", 'B634AB5640E258563C536E658CAD87080553DF6F34F62269A21D554844E58BFE')
    )
    foreach ($item in $notices) {
        $url, $digest = $item
        $file = Join-Path "$app/licenses" ($url.Split('/')[-1])
        Invoke-WebRequest -Uri $url -OutFile $file -TimeoutSec 30 -MaximumRetryCount 2
        if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $digest) {
            throw "Unexpected license content from $url"
        }
    }

    $required = 'LocalAudioPlayer.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll',
        'Qt6Network.dll', 'Qt6Sql.dll', 'Qt6Multimedia.dll', 'platforms/qwindows.dll',
        'multimedia/ffmpegmediaplugin.dll', 'sqldrivers/qsqlite.dll', 'tls/qschannelbackend.dll',
        'avcodec-61.dll', 'avformat-61.dll', 'avutil-59.dll', 'swresample-5.dll', 'swscale-8.dll',
        'tag.dll', 'z.dll', 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'
    foreach ($name in $required) {
        if (!(Test-Path -LiteralPath "$app/$name" -PathType Leaf)) { throw "Missing $name" }
    }

    $zip = Join-Path $stage 'package.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory($app, $zip, 'Optimal', $true)
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    Copy-Item -LiteralPath $zip -Destination $archive -Force
    [IO.File]::WriteAllText("$archive.sha256", "$hash  $([IO.Path]::GetFileName($archive))`n", [Text.Encoding]::ASCII)
    Write-Host "Created $archive"
} finally {
    # Delete only the unique directory created by this invocation.
    $resolved = [IO.Path]::GetFullPath($stage)
    if ([IO.Path]::GetDirectoryName($resolved) -eq $build -and
        [IO.Path]::GetFileName($resolved) -match '^package-[0-9a-f]{32}$' -and
        (Test-Path -LiteralPath $resolved)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
