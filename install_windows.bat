@echo off
REM Right-click -> Run as administrator
set SRC=%~dp0build\GhostKit_artefacts\Release\VST3\GhostKit.vst3
set DST=%CommonProgramFiles%\VST3\GhostKit.vst3
if not exist "%SRC%" (echo Run build_windows.bat first & exit /b 1)
xcopy "%SRC%" "%DST%" /E /I /Y
echo Installed to %DST%
echo In FL Studio: Options ^> Manage plugins ^> Find installed plugins
pause
