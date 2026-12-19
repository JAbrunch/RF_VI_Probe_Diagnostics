@echo off
setlocal
cd /d "%~dp0"
echo.
echo RF V/I Probe - 3-second mean, variance, and standard deviation GUI (build v3)
echo.
echo IMPORTANT: Stop your existing bridge/GUI process before running this.
echo New browser address: http://127.0.0.1:8766
echo.
py host\bridge.py --board 192.168.1.10 --calibration-csv calibration_rebuilt_2026-12-09_final.csv --port 8766 --open-browser
if errorlevel 1 (
  echo.
  echo Startup failed. Check the error shown above.
)
pause
