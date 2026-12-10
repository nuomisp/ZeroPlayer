<#
.SYNOPSIS
    Prepare ZeroPlayer on Windows x64. Download and system settings are opt-in.
.EXAMPLE
    .\setup.ps1 -DownloadLibMpv
.EXAMPLE
    .\setup.ps1 -SkipBuild -RegisterAssociations
#>
[CmdletBinding()]
param(
    [switch]$DownloadLibMpv,
    [switch]$SkipBuild,
    [switch]$PreferHighPerformanceGpu,
    [switch]$RegisterAssociations,
    [switch]$StartDaemon,
    [switch]$RegisterSystem
)

$ErrorActionPreference = 'Stop'
$isSourceRepo = Test-Path -LiteralPath (Join-Path $PSScriptRoot 'src\main.cpp') -PathType Leaf
$targetDir = if ($isSourceRepo) { Join-Path $PSScriptRoot 'dist' } else { $PSScriptRoot }
$dllTarget = Join-Path $targetDir 'libmpv-2.dll'
$exeTarget = Join-Path $targetDir 'ZeroPlayer.exe'

function Install-PinnedLibMpv {
    # Update the archive name, URL and published digest together.
    $archiveName = 'mpv-dev-x86_64-20261209-git-afd386480c.7z'
    $archiveUrl = "https://github.com/shinchiro/mpv-winbuild-cmake/releases/download/20261209/$archiveName"
    $expectedSha256 = 'd35ca20b1e431ccee2fc2d3ba0da37d7f8734656af4377eec1315ac3f199e69b'
    $tar = Get-Command 'tar.exe' -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if (-not $tar) {
        throw 'Windows tar.exe is required for the verified download. You can also extract the pinned archive manually and place libmpv-2.dll beside ZeroPlayer.exe.'
    }

    $temp = Join-Path $targetDir ('.libmpv-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $temp | Out-Null
    try {
        $archive = Join-Path $temp $archiveName
        Write-Host "Downloading $archiveName from shinchiro/mpv-winbuild-cmake..."
        Invoke-WebRequest -Uri $archiveUrl -OutFile $archive -UseBasicParsing -TimeoutSec 120

        $actualSha256 = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
        if ($actualSha256 -ne $expectedSha256) {
            throw "SHA-256 mismatch for $archiveName. The archive was not extracted. Expected $expectedSha256, received $actualSha256."
        }

        Write-Host "SHA-256 verified: $actualSha256"
        & $tar.Source -xf $archive -C $temp
        if ($LASTEXITCODE -ne 0) {
            throw 'Failed to extract the verified libmpv archive.'
        }
        $dlls = @(Get-ChildItem -LiteralPath $temp -Filter 'libmpv-2.dll' -File -Recurse)
        if ($dlls.Count -ne 1) {
            throw 'Expected exactly one libmpv-2.dll in the verified archive.'
        }
        [IO.File]::Move($dlls[0].FullName, $dllTarget)
        Write-Host "Installed $dllTarget"
    } finally {
        Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
    }
}

if ($isSourceRepo -and -not $SkipBuild) {
    $build = Join-Path $PSScriptRoot 'build.bat'
    & $build
    if ($LASTEXITCODE -ne 0) {
        throw 'MSVC build failed. If ZeroPlayer is running, close it completely with Shift+Esc and retry.'
    }
}

if (-not (Test-Path -LiteralPath $exeTarget -PathType Leaf)) {
    throw "ZeroPlayer.exe was not found at $exeTarget. Extract the full Win64 package or run build.bat first."
}

if (-not (Test-Path -LiteralPath $dllTarget -PathType Leaf)) {
    if (-not $DownloadLibMpv) {
        throw 'Place a trusted x64 libmpv-2.dll beside ZeroPlayer.exe or explicitly rerun with -DownloadLibMpv.'
    }
    Install-PinnedLibMpv
} else {
    Write-Host "Using the existing DLL: $dllTarget"
}

# Keep the old combined switch for callers that already opt into both settings.
if ($PreferHighPerformanceGpu -or $RegisterSystem) {
    $gpuPreferences = 'HKCU:\Software\Microsoft\DirectX\UserGpuPreferences'
    if (-not (Test-Path -LiteralPath $gpuPreferences)) {
        New-Item -Path $gpuPreferences -Force | Out-Null
    }
    New-ItemProperty -LiteralPath $gpuPreferences -Name $exeTarget -Value 'GpuPreference=2;' -PropertyType String -Force | Out-Null
    Write-Host 'Requested the high-performance GPU for this executable.'
}

if ($RegisterAssociations -or $RegisterSystem) {
    $register = Start-Process -FilePath $exeTarget -ArgumentList '--register-default' -Wait -PassThru
    if ($register.ExitCode -ne 0) {
        throw "File association registration failed (exit code $($register.ExitCode))."
    }
    Write-Host 'Added ZeroPlayer to Windows Default apps. Choose your defaults in Windows Settings.'
}

if ($StartDaemon) {
    Start-Process -FilePath $exeTarget -ArgumentList '--daemon' -WorkingDirectory $targetDir
    Write-Host 'Started ZeroPlayer warm standby for this session.'
}

Write-Host "Ready: $exeTarget"
