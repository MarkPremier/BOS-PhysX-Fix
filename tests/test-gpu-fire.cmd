@echo off
setlocal
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x86" (
    echo Open an x86 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
cd /d "%~dp0"
cl /nologo /W3 /EHsc /O2 /MT /I".." trilogy-gpu-fire.cpp ..\BoSPhysXGpu284.lib delayimp.lib /link /DELAYLOAD:BoSPhysXGpu284.dll
if errorlevel 1 exit /b %errorlevel%
set "PATH=%~dp0..;%PATH%"
trilogy-gpu-fire.exe
exit /b %errorlevel%
