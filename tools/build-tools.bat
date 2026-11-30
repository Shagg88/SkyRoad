@echo off
rem Builds the SDK's two recompiler tools (xbe_symbols, xbe_recomp) with Visual Studio's Clang and Ninja.
rem Uses every CPU core (Ninja's default). Exit codes: 1 no Visual Studio, 2 configure failed, 3 build failed.
setlocal
cd /d C:\CrimsonSkies-Recomp
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio with C++ not found & exit /b 1)
echo Visual Studio: %VSDIR%
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=amd64 -host_arch=amd64 >nul
set "VSCMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%VSCMAKE%\CMake\bin;%VSCMAKE%\Ninja;%VSDIR%\VC\Tools\Llvm\x64\bin;%PATH%"
if exist "%ProgramFiles%\LLVM\bin\clang++.exe" set "PATH=%ProgramFiles%\LLVM\bin;%PATH%"
for /f "tokens=*" %%v in ('clang++ --version ^| findstr /i version') do echo %%v
for /f "tokens=*" %%v in ('cmake --version ^| findstr /i version') do echo %%v
echo CPU threads: %NUMBER_OF_PROCESSORS%
cmake --preset release || exit /b 2
cmake --build out\build\release --target xbe_symbols xbe_recomp || exit /b 3
exit /b 0
