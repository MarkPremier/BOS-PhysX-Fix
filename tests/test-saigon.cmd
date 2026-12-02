@echo off
setlocal
if not defined BOS_SDK264 (
    echo Set BOS_SDK264 to the PhysX 2.6.4 SDKs directory.
    exit /b 1
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x86" (
    echo Open an x86 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
cd /d "%~dp0"
cl /nologo /W3 /EHsc /O2 /MT /I"%BOS_SDK264%\Foundation\include" /I"%BOS_SDK264%\Physics\include" /I"%BOS_SDK264%\Cooking\include" /I"%BOS_SDK264%\PhysXLoader\include" saigon-effects.cpp
if errorlevel 1 exit /b %errorlevel%
saigon-effects.exe "%~dp0..\PhysXLoader.dll"
exit /b %errorlevel%
