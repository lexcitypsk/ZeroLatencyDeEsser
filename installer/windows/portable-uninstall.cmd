@echo off
rem Zero Latency De-Esser - remove the per-user install.

setlocal
set "DST=%LOCALAPPDATA%\Programs\Common\VST3\ZeroLatencyDeEsser.vst3"

if not exist "%DST%" (
    echo Plug-in is not installed for this user.
    pause
    exit /b 0
)

del /F /Q "%DST%"
if errorlevel 1 (
    echo ERROR: could not delete the plug-in. Close your DAW and try again.
    pause
    exit /b 1
)

echo Removed: "%DST%"
pause
