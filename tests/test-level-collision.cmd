@echo off
setlocal
if not defined BOS_SDK264 (
    echo Set BOS_SDK264 to the PhysX 2.6.4 SDKs directory.
    exit /b 1
)
if not defined BOS_GAME_DIR set "BOS_GAME_DIR=C:\Program Files (x86)\Kylotonn Entertainment\Bet on soldier"
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x86" (
    echo Open an x86 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
cd /d "%~dp0"
if not exist level-out mkdir level-out
copy /y "%BOS_GAME_DIR%\NxCooking.dll" level-out\ >nul || exit /b 1
copy /y ..\PhysXLoader.dll level-out\ >nul || exit /b 1
copy /y ..\BoSPhysXGpu284.dll level-out\ >nul || exit /b 1
lib /nologo /def:nxcooking241.def /machine:x86 /out:level-out\NxCooking.lib >nul || exit /b 1
cl /nologo /O2 /MT /LD fake-ktgame.cpp /Fe:level-out\KT_Game.dll /Fo:level-out\ /link level-out\NxCooking.lib || exit /b 1
cl /nologo /std:c++17 /W3 /EHsc /O2 /MT /I"%BOS_SDK264%\Foundation\include" /I"%BOS_SDK264%\Physics\include" /I"%BOS_SDK264%\PhysXLoader\include" level-collision.cpp /Fe:level-out\level-collision.exe /Fo:level-out\ || exit /b 1
level-out\level-collision.exe "%~dp0level-out\KT_Game.dll" "%~dp0level-out\PhysXLoader.dll"
set result=%errorlevel%
echo exit code %result%
type level-out\BoS-PhysX.log
exit /b %result%
