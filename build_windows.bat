@echo off
REM Requires: Visual Studio 2022 (Desktop C++ workload), CMake, Git
cmake -B build -G "Visual Studio 17 2022" -A x64 || goto :err
cmake --build build --config Release --target GhostKit_VST3 || goto :err
cmake --build build --config Release --target GhostKit_Standalone || goto :err
echo.
echo Built: build\GhostKit_artefacts\Release\VST3\GhostKit.vst3
echo        build\GhostKit_artefacts\Release\Standalone\GhostKit.exe  (runs without FL Studio)
echo Next: run install_windows.bat as Administrator, or compile GhostKit.iss with Inno Setup for GhostKit-Setup.exe
exit /b 0
:err
echo BUILD FAILED
exit /b 1
