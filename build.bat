@echo off
setlocal
cd /d "%~dp0"

if /I "%~1"=="clean" (
    if exist obj rmdir /s /q obj
    if exist JassConsole.mix del /q JassConsole.mix
    echo Cleaned build artifacts.
    exit /b 0
)

if not exist "src\natives_generated.h" (
    echo ERROR: src\natives_generated.h is missing.
    echo Run tools\gen.ps1 to regenerate it, or restore the file from the repository.
    goto :error
)
if not exist "src\ujapi_generated.h" (
    echo ERROR: src\ujapi_generated.h is missing.
    goto :error
)

where cl >nul 2>nul
if not errorlevel 1 goto :have_cl

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :no_cl
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto :no_cl
if not exist "%VSPATH%\VC\Auxiliary\Build\vcvarsall.bat" goto :no_cl
call "%VSPATH%\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul
where cl >nul 2>nul
if errorlevel 1 goto :no_cl

:have_cl
if not exist obj mkdir obj
cl /nologo /LD /O2 /MT /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /utf-8 /Fo:obj\ /Fd:obj\ src\*.cpp /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib advapi32.lib /OUT:JassConsole.mix
if errorlevel 1 goto :error

echo.
echo Build OK: %~dp0JassConsole.mix
echo Copy it to the Warcraft III folder (it is loaded automatically as a .mix plugin).
exit /b 0

:no_cl
echo ERROR: cl.exe not found.
echo Install Visual Studio with "Desktop development with C++" (x86 tools),
echo or run this script from a Developer Command Prompt.
goto :error

:error
echo.
echo BUILD FAILED
exit /b 1
