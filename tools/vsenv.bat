@echo off
rem Runs a command inside the Visual Studio x64 developer environment, with the CMake, Ninja and clang-cl that
rem come with Visual Studio on the PATH. Needs Visual Studio 2022 or newer with the "C++ Clang tools" component.
rem Usage: tools\vsenv.bat <command> [args...]
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio was not found. Install Visual Studio 2022 or newer with "Desktop development with C++" and "C++ Clang tools".
  exit /b 1
)
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
  echo Visual Studio with the C++ tools was not found.
  exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
set "PATH=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%VSDIR%\VC\Tools\Llvm\x64\bin;%PATH%"
%*
