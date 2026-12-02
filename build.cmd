@echo off
setlocal
if not defined BOS_SDK264 (
    echo Set BOS_SDK264 to the PhysX 2.6.4 SDKs directory.
    exit /b 1
)
if not defined BOS_SDK284 (
    echo Set BOS_SDK284 to the PhysX 2.8.4 SDKs directory.
    exit /b 1
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x86" (
    echo Open an x86 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
cd /d "%~dp0"
rem The 2.8.4 GPU bridge is compiled on its own against the 2.8.4 headers; only
rem plain C types cross bridge284.h. Separate DLLs also keep SDK inline COMDATs apart.
cl /nologo /c /O2 /MT /W3 /EHsc /DWIN32 /D_CRT_SECURE_NO_WARNINGS /I"%BOS_SDK284%\Physics\include" /I"%BOS_SDK284%\Foundation\include" /I"%BOS_SDK284%\PhysXLoader\include" /I"%BOS_SDK284%\Cooking\include" bridge284.cpp
if errorlevel 1 exit /b %errorlevel%
link /nologo /DLL /MACHINE:X86 /OUT:BoSPhysXGpu284.dll /DEF:BoSPhysXGpu284.def bridge284.obj
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W3 /EHsc /O2 /MT /LD /D_CRT_SECURE_NO_WARNINGS /I"%BOS_SDK264%\Foundation\include" /I"%BOS_SDK264%\Physics\include" /I"%BOS_SDK264%\Cooking\include" /I"%BOS_SDK264%\PhysXLoader\include" PhysXLoader.cpp Legacy241.cpp SaigonGpu.cpp BoSPhysXGpu284.lib delayimp.lib /link /DEF:PhysXLoader.def /MACHINE:X86 /DELAYLOAD:BoSPhysXGpu284.dll
exit /b %errorlevel%
