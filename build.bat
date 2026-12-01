@echo off
rem Build libglover64 with clang-cl + Ninja (Visual Studio 2022+/18 with the LLVM component).
call "%~dp0..\EarthwormJimRe3D\tools\vsenv.bat" cmake -S "%~dp0." -B "%~dp0build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
if errorlevel 1 exit /b 1
call "%~dp0..\EarthwormJimRe3D\tools\vsenv.bat" cmake --build "%~dp0build"
