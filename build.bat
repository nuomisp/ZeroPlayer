@echo off
setlocal
pushd "%~dp0" || exit /b 1
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto build
if defined ZEROPLAYER_VCVARS (
    if exist "%ZEROPLAYER_VCVARS%" (
        call "%ZEROPLAYER_VCVARS%"
        if errorlevel 1 goto failed
        goto build
    )
)
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto missing
for /f "usebackq delims=" %%V in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "zpVsRoot=%%V"
if not defined zpVsRoot goto missing
call "%zpVsRoot%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 goto failed
:build
if not exist dist mkdir dist
if not exist dist goto failed
rc.exe /nologo /I src /fo dist\app.res src\app.rc
if errorlevel 1 goto failed
cl.exe /nologo /utf-8 /std:c++20 /O2 /EHsc /GL /DNDEBUG ^
    src\main.cpp dist\app.res /Fe:dist\ZeroPlayer.exe /Fo:dist\main.obj ^
    /link /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF ^
    /MANIFEST:EMBED /MANIFESTINPUT:src\app.manifest
if errorlevel 1 goto failed
rc.exe /nologo /I src\clip /fo dist\clip.res src\clip\clip.rc
if errorlevel 1 goto failed
cl.exe /nologo /utf-8 /std:c++20 /O2 /EHsc /DNDEBUG /LD ^
    src\clip\clip.cpp dist\clip.res /Fe:dist\ZeroClip.dll /Fo:dist\clip.obj ^
    /link /IMPLIB:dist\ZeroClip.lib /OPT:REF /OPT:ICF
if errorlevel 1 goto failed
del /q dist\main.obj dist\app.res dist\clip.obj dist\clip.res dist\ZeroClip.lib dist\ZeroClip.exp >nul 2>&1
echo [OK] Built dist\ZeroPlayer.exe
popd
exit /b 0
:missing
echo [ERROR] Install the Visual Studio 2022+ x64 C++ build tools and Windows 10/11 SDK.
:failed
echo [ERROR] Build failed. If LNK1104 occurs on ZeroPlayer.exe, run "dist\ZeroPlayer.exe --quit" first.
popd
exit /b 1
