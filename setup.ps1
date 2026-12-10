<#
.SYNOPSIS
    ZeroPlayer One-Click Setup & Build Script (Windows 10/11 x64)
.DESCRIPTION
    1. Locates an existing x64 libmpv-2.dll on the machine or downloads the latest
       official release from shinchiro/mpv-winbuild-cmake on GitHub.
    2. Builds ZeroPlayer.exe automatically via build.bat if running from source.
    3. Optionally binds High-Performance Discrete GPU preference and registers
       ZeroPlayer in Windows Default Apps (-RegisterSystem) and launches warm
       standby daemon (-StartDaemon).
.EXAMPLE
    .\setup.ps1
    .\setup.ps1 -RegisterSystem -StartDaemon
#>
[CmdletBinding()]
param(
    [switch]$DownloadLibMpv,
    [switch]$SkipBuild,
    [switch]$RegisterSystem,
    [switch]$StartDaemon
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

# Support both source repository layout (dist\) and flat Release zip layout
$isSourceRepo = Test-Path (Join-Path $root 'src\main.cpp')
$targetDir = if ($isSourceRepo) { Join-Path $root 'dist' } else { $root }
if (-not (Test-Path $targetDir)) {
    New-Item -ItemType Directory -Path $targetDir -Force | Out-Null
}

$dllTarget = Join-Path $targetDir 'libmpv-2.dll'
$exeTarget = Join-Path $targetDir 'ZeroPlayer.exe'

Write-Host '=== ZeroPlayer Setup ===' -ForegroundColor Cyan

# 1. Ensure libmpv-2.dll is present
if ((Test-Path $dllTarget) -and (-not $DownloadLibMpv)) {
    Write-Host "[OK] Found libmpv-2.dll: $dllTarget" -ForegroundColor Green
} else {
    $localCandidates = @()
    if ($env:ZEROPLAYER_LIBMPV) {
        if (Test-Path $env:ZEROPLAYER_LIBMPV -PathType Container) {
            $localCandidates += (Join-Path $env:ZEROPLAYER_LIBMPV 'libmpv-2.dll')
        } else {
            $localCandidates += $env:ZEROPLAYER_LIBMPV
        }
    }
    if ($env:LOCALAPPDATA) {
        $localCandidates += (Join-Path $env:LOCALAPPDATA 'Programs\mpv.net\libmpv-2.dll')
        $localCandidates += (Join-Path $env:LOCALAPPDATA 'Programs\mpv\libmpv-2.dll')
    }
    if ($env:ProgramFiles) {
        $localCandidates += (Join-Path $env:ProgramFiles 'mpv.net\libmpv-2.dll')
        $localCandidates += (Join-Path $env:ProgramFiles 'mpv\libmpv-2.dll')
    }
    if ($env:USERPROFILE) {
        $localCandidates += (Join-Path $env:USERPROFILE 'scoop\apps\mpv\current\libmpv-2.dll')
        $localCandidates += (Join-Path $env:USERPROFILE 'scoop\apps\mpvnet\current\libmpv-2.dll')
    }
    $mpvCmd = Get-Command 'mpv.exe' -ErrorAction SilentlyContinue
    if ($mpvCmd) {
        $localCandidates += (Join-Path (Split-Path $mpvCmd.Source -Parent) 'libmpv-2.dll')
    }

    $copiedLocal = $false
    if (-not $DownloadLibMpv) {
        foreach ($cand in $localCandidates) {
            if ($cand -and (Test-Path $cand -PathType Leaf)) {
                Copy-Item -Path $cand -Destination $dllTarget -Force
                Write-Host "[OK] Copied local libmpv-2.dll from: $cand" -ForegroundColor Green
                $copiedLocal = $true
                break
            }
        }
    }

    if (-not $copiedLocal) {
        Write-Host '[..] Querying latest x64 libmpv release from GitHub (shinchiro/mpv-winbuild-cmake)...' -ForegroundColor Yellow
        $headers = @{ 'User-Agent' = 'ZeroPlayer-Setup' }
        $release = Invoke-RestMethod -Uri 'https://api.github.com/repos/shinchiro/mpv-winbuild-cmake/releases/latest' -Headers $headers
        $asset = $release.assets | Where-Object { $_.name -match '^mpv-dev-x86_64-[0-9].*\.7z$' } | Select-Object -First 1
        if (-not $asset) {
            $asset = $release.assets | Where-Object { $_.name -match '^mpv-dev-x86_64.*\.7z$' } | Select-Object -First 1
        }
        if (-not $asset) {
            throw 'Could not locate mpv-dev-x86_64 archive in latest release. Please place libmpv-2.dll into dist\ manually.'
        }

        $tmpDir = Join-Path ([IO.Path]::GetTempPath()) ("zeroplayer_mpv_" + [Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $tmpDir -Force | Out-Null
        try {
            $archivePath = Join-Path $tmpDir $asset.name
            Write-Host "[..] Downloading $($asset.name) ($([Math]::Round($asset.size / 1MB, 1)) MB)..." -ForegroundColor Yellow
            Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $archivePath -UseBasicParsing

            $extracted = $false
            $tarCmd = Get-Command 'tar.exe' -ErrorAction SilentlyContinue
            if ($tarCmd) {
                & $tarCmd.Source -xf $archivePath -C $tmpDir 2>$null
                if ($LASTEXITCODE -eq 0) { $extracted = $true }
            }
            if (-not $extracted) {
                $sevenZip = @('7z.exe', "$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") |
                    Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
                if ($sevenZip) {
                    & $sevenZip x $archivePath "-o$tmpDir" -y | Out-Null
                    if ($LASTEXITCODE -eq 0) { $extracted = $true }
                }
            }
            $foundDll = Get-ChildItem -Path $tmpDir -Filter 'libmpv-2.dll' -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
            if (-not $foundDll) {
                throw 'Failed to extract .7z archive (install 7-Zip or use Windows 11 built-in tar.exe), or place libmpv-2.dll manually.'
            }
            Copy-Item -Path $foundDll.FullName -Destination $dllTarget -Force
            Write-Host "[OK] Downloaded and configured libmpv-2.dll -> $dllTarget" -ForegroundColor Green
        } finally {
            Remove-Item -Path $tmpDir -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}

# 2. Build ZeroPlayer.exe if running inside source repo
$buildBat = Join-Path $root 'build.bat'
if ($isSourceRepo -and (Test-Path $buildBat) -and (-not $SkipBuild)) {
    if (Test-Path $exeTarget) {
        Start-Process -FilePath $exeTarget -ArgumentList '--quit' -WindowStyle Hidden -Wait -ErrorAction SilentlyContinue
        Stop-Process -Name 'ZeroPlayer' -Force -ErrorAction SilentlyContinue
    }
    Write-Host '[..] Building ZeroPlayer.exe (MSVC x64 C++20)...' -ForegroundColor Yellow
    & cmd.exe /c "`"$buildBat`""
    if ($LASTEXITCODE -ne 0) {
        throw 'MSVC build failed. Ensure Visual Studio 2022+ Desktop development with C++ workload is installed.'
    }
}

# 3. Optional Windows GPU & file-association registration
if ($RegisterSystem -and (Test-Path $exeTarget)) {
    $gpuRegPath = 'HKCU:\Software\Microsoft\DirectX\UserGpuPreferences'
    if (-not (Test-Path $gpuRegPath)) {
        New-Item -Path $gpuRegPath -Force | Out-Null
    }
    New-ItemProperty -Path $gpuRegPath -Name $exeTarget -Value 'GpuPreference=2;' -PropertyType String -Force | Out-Null
    Write-Host '[OK] Bound ZeroPlayer.exe to High-Performance GPU (GpuPreference=2;)' -ForegroundColor Green

    Start-Process -FilePath $exeTarget -ArgumentList '--register-default' -Wait
    Write-Host '[OK] Registered ZeroPlayer media & image file associations in HKCU.' -ForegroundColor Green
}

# 4. Optional warm-resident daemon launch
if ($StartDaemon -and (Test-Path $exeTarget)) {
    Start-Process -FilePath $exeTarget -ArgumentList '--daemon' -WorkingDirectory $targetDir
    Write-Host '[OK] Started ZeroPlayer warm-resident background daemon.' -ForegroundColor Green
}

Write-Host ''
Write-Host "Setup complete! Executable: $exeTarget" -ForegroundColor Cyan
