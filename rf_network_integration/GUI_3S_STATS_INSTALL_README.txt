RF V/I PROBE - 3 SECOND STATISTICS + STD DEVIATION, GUI BUILD v3
===============================================================

Changes from the working v2 GUI:
- Adds a third 3-second statistic (standard deviation) to each of the
  Voltage RMS, Current RMS, Phase, and Real Power cards.
- Preserves existing 3s mean and population variance and all live values.
- Std dev = sqrt(population variance) and uses the original measurement
  units: V, A, degrees, and W (phase stays wrap-aware).
- No changes to DSP, calibration coefficients, FPGA image, or firmware.

INSTALL PATCH ZIP
1. Stop your existing Python bridge with Ctrl+C.
2. Unzip this patch in the DIRECTORY ABOVE your existing rf_network_integration
   folder, allowing the named files to overwrite. Don't create a nested folder.
3. From INSIDE rf_network_integration, run:
     py host\bridge.py --board 192.168.1.10 --calibration-csv calibration_rebuilt_2026-12-09_final.csv --port 8766
4. Open http://127.0.0.1:8766 . If the page was previously open, use Ctrl+Shift+R.
5. Verify the title says "3-second statistics + std dev · GUI build v3".
6. Each card shows a 3s mean, variance, and std dev after 3 seconds of
   settled acquisition. Values refresh at the end of consecutive windows.

Troubleshooting: http://127.0.0.1:8766/api/version should display
"3s-statistics-stddev-v3". If it doesn't, stop the stale bridge process.
