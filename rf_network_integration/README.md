# RF V/I networking integration package

Prepared against the four uploaded branch ZIP snapshots on October 23, 2026. This is a new application and host package, not a modification to the uploaded archives. PL RTL is unchanged.

## Code navigation

See [the code map](docs/code_map.md) for the firmware functions, host receiver, calibration, and GUI frequency-control path. The October 26 refactor applies CJ’s PA1 comment/brace style and separates startup, command actions, replies, and capture servicing into named helpers. Protocol and acquisition behavior are preserved.

## Scope and design choice

This implementation uses TCP for complete processed-measurement recording, with separate command (7000) and binary data (7001) connections. UDP is not implemented. The choice follows the requirement to export every collected processed record. TCP is not a guarantee against acquisition overflow: the firmware detects a full ring, stops rearming DMA, and reports an incomplete capture. Hardware FIFO/sample loss must also be validated independently.

The browser refreshes the latest snapshot at 4 Hz; the recorder saves every received record without depending on browser polling. Recording starts when acquisition starts and stops after the final completed DMA block drains. The file begins with the first completed DMA block of a run; it is not a claim to preserve all physical ADC samples before/after the requested interval.

## What is included

| Location | Purpose |
|---|---|
| firmware/src/main.c | Nonblocking command handling; configured frequency; run metadata |
| firmware/src/capture_ring.c | Eight DMA receive buffers with producer/consumer ownership; sticky faults |
| firmware/src/rf_network.c | Static IPv4, lwIP servicing, command server, bounded binary transmission |
| firmware/src/dds_control.c | Josh's DDS register programming, retained |
| firmware/src/zmod_calibration.c | Josh's factory ADC calibration reader, retained |
| firmware/src/platform.c | Working SDT timer integration from Josh's echo example |
| host/bridge.py | Board receiver, binary recorder, HTTP API and static web server |
| host/protocol.py | Framing, continuity checks, ADC scaling and phase correction |
| host/export_csv.py | Full recorded-data conversion to CSV |
| host/simulator.py | Laptop-only substitute for the board's two TCP endpoints |
| host/web | Adapted CJ dashboard with acquisition buttons, time window, CSV export |
| docs/architecture.md | C4 context, deployment/container, and PS component views |
| tests | Protocol and simulator-to-HTTP/CSV integration checks |

## 1. Test at home first — no board or instruments

From `rf_network_integration`, launch the simulator, bridge, and browser together:

```sh
python3 host/run_gui.py
```

On Windows use `py -3 host/run_gui.py`. Use `--port 8766` if a GUI is already on 8765.
Select µHz, mHz, Hz, kHz, or MHz and enter a simulated frequency from 1 µHz through 20 MHz in 1 µHz increments. Hardware mode uses the firmware’s 4–8 MHz range.
After an acquisition, click **Stop and verify recording** before closing the launcher with Ctrl+C.

Terminal 1:

```bash
python3 host/simulator.py --fragment
```

Terminal 2:

```bash
python3 host/bridge.py --board 127.0.0.1 --source simulation
```

Open http://127.0.0.1:8765. Click Start acquisition, change the time window, set frequency, then Stop and verify recording. Export a CSV snapshot. The simulation changes the configured frequency and metadata; it does not simulate the full frequency response of the DSP/sensors.

The default capture filename is unique and is printed in the terminal. Existing capture/export files are never overwritten. Keep the `.rvi` binary and `.rvi.json` manifest together. Binary headers preserve factory-gain factors, frequency, nominal sample rate, sequence, and run metadata.

For a complete offline CSV, substitute your actual capture name and a new output name:

```bash
python3 host/export_csv.py captures/ACTUAL_CAPTURE.rvi measurements.csv
```

The browser export is a snapshot ending at the most recent complete frame when requested. Stop first for a finalized run. A CSV alone does not prove capture completeness; inspect the manifest and board status. No automatic reconnect/resume is implemented: a broken data connection ends the recording, requests stop, and requires a fresh board application and bridge session.

## 2. Build a separate Vitis application

1. Preserve your current working applications. Use the hardware XSA matching Josh's current two-channel DMA design with the programmable DDS, DMA interrupt, PS GEM, and TTC0.
2. In Vitis 2025.1, use the SDT standalone Cortex-A9 platform and create an **lwIP Echo Server** application named `rf_network`. This generates the appropriate hardware/template metadata. Do not use the earlier single-channel platform by assumption.
3. Retain Josh's validated BSP settings: lwip220 DHCP enabled, DHCP ACD check enabled, pbuf pool 2048; xiltimer interval timer enabled, sleep timer `ps7_scutimer_0`, tick timer `ps7_ttc_0`. Regenerate/build the platform.
4. In the new application's source directory, replace the example application sources with the supplied `firmware/src` files. Keep/regenerate hardware-derived `Lwip_echo_serverExample.cmake` and `platform_config.h.in` from your new template when they differ from this snapshot. The package's copies document the uploaded hardware; they are not universal platform files. Avoid retaining the old echo `main.c` or `echo.c` in the build.
5. `UserConfig.cmake` explicitly lists main.c, dds_control.c, capture_ring.c, rf_network.c, platform.c, zmod_calibration.c, interrupts.c. `CMakeLists.txt` links lwip220 and xiltimer. Confirm these source files are present in the actual Vitis build log.
6. Use the supplied linker script only with the matching DDR map. It comes from the working echo application and reserves 40 KiB each for heap and stack. The DMA ring uses about 768 KiB of DDR BSS. Review the linker map and lwIP memory configuration.
7. Build and inspect warnings. Program the matching FPGA hardware and run the ELF. The firmware intentionally starts STOPPED with configured DDS frequency 6.5 MHz; it does not ask for UART input.

The source requires SDT; it intentionally rejects the legacy non-SDT interrupt path. The ARM assembly critical sections preserve the prior IRQ mask. Interrupt registration uses the mapping in Josh's source (`IntrId[0]`); confirm the generated DMA config maps that entry to S2MM on the actual XSA.

## 3. Connect the real board

Board static IPv4: **192.168.1.10/24**. This application deliberately skips the original DHCP wait; keep the BSP configuration above for template compatibility. Its gateway is 0.0.0.0 for the direct link. MAC is a locally administered value; change it if operating multiple boards.

Set the laptop wired NIC to an unused address such as **192.168.1.2/24**. Leave wired gateway/DNS unset for the local cable; avoid overlap with Wi-Fi. Verify UART startup and `ping -c 4 192.168.1.10`.

```bash
python3 host/bridge.py --board 192.168.1.10
```

Open http://127.0.0.1:8765. Start a short capture, Stop and verify, inspect UART and the manifest, and export CSV. Do this before a long run.

The bridge binds HTTP to localhost, uses no external packages, and never advertises the laptop service to the LAN by default. The board accepts one command client and one data receiver.

## 4. Commands and frequency behavior

Wire requests are ASCII lines: `<request_id> STATUS`, `START`, `STOP`, or `SET_FREQUENCY <integer_hz>`. JSON responses echo the request ID. One request may be outstanding per control connection. A command timeout is not automatically retried because the action may already have happened.

STOP requests a stop after the currently armed DMA buffer completes. The bridge keeps receiving, checks completed-block counts against saved record counts, waits for drain, then fsyncs the capture. If the PL supplies no data, the pending transfer may never finish: the bridge reports a timeout, continues serving the UI, and does not claim completeness. Diagnose/reset the hardware manually; an abort/reset command is not included.

The GUI frequency operation reads current state, stops and drains, calls `dds_set_frequency`, and restarts only if acquisition was previously running. The ARM validates 4–8 MHz. The same frequency is embedded in every block and used by the laptop phase-skew correction. The response confirms GPIO register readback, not independent DDS acceptance or measured RF frequency.

The first four blocks of every run carry a settling flag. This is a conservative **placeholder interval**, not a measured proof of FIR/FIFO settling. All flagged records remain in the CSV. PL stream gate is left open, matching the existing continuously flowing DSP approach; the package does not flush FIR/FIFO state. Old queued samples and TLAST alignment after stop/start or retuning must be characterized on hardware before assigning new-frequency metadata as physically validated. Do not silently exclude or relabel those transition records.

## 5. Recording semantics and failure policy

- Data consists of 4096 paired records per block, 24 bytes per record (current first, then voltage). Both halves contain a 48-bit little-endian unsigned magnitude and a signed phase.
- At nominal 100 k paired records/s, payload is 2.4 MB/s and a buffer takes 40.96 ms. These values come from the uploaded design, not a throughput measurement performed here.
- Eight ring slots provide roughly 328 ms of raw block capacity; actual headroom is smaller because a slot may be filling or transmitting. TCP stack buffers are separate and finite.
- A slot is released only after its entire frame is copied into lwIP using `TCP_WRITE_FLAG_COPY`. It need not wait for remote ACK because lwIP then owns a separate copy.
- A full ring halts further DMA rearming and sets a sticky incomplete fault. No occupied slot is reused. Restart the application after investigating. This preserves completed buffers but does not preserve an unlimited continuing PL stream.
- Sequence and first-record checks detect missing/duplicate *DMA blocks at the application interface*. They cannot detect samples lost upstream inside PL; there is no hardware sample counter in the current 24-byte record.
- Nominal time is record_index / 100000. It is not a hardware timestamp and does not include between-run pauses.
- A normal Stop compares board completed blocks and laptop record counts. Power loss, a disk failure, or an abrupt disconnect may leave an incomplete final capture; the manifest records failure. Final fsync is performed on verified Stop, not on every block.
- Binary recording runs independently of CSV conversion. For high-rate/long captures, export offline after stopping to avoid disk/CPU contention.

## 6. Calibration and physical quantities

ADC factory gain and Josh's DSP scaling are applied on the laptop to every exported record. Raw values are also retained. Conversion mirrors the supplied double-precision formulas; results may differ slightly from the firmware's integer rounding.

The channel labeled current still measures an ADC input voltage. Physical probe voltage/current and real power remain unavailable unless you explicitly provide calibrated sensor conversion factors:

```text
--voltage-scale PHYSICAL_VOLTS_PER_ADC_VOLT
--current-v-per-a ADC_VOLTS_PER_AMP
```

These are positive scalar conversions, not a full frequency-dependent capacitive/Rogowski sensor model. Use them only where calibration establishes their validity; retuning may invalidate sensor calibration. No physical sensor phase compensation has been added. The inherited 9.93 ns correction addresses the characterized channel skew only.

Real power uses sinusoidal RMS values and corrected phase. The waveform remains normalized reconstructed sinusoids with an adjustable total time window; it is not a raw ADC capture or harmonic/distortion measurement. Sequence flags and calibration state remain available in CSV.

## 7. Hardware acceptance checklist

- [ ] ARM toolchain builds and links all new files against the matching BSP.
- [ ] Ping and both TCP connections work while acquisition runs.
- [ ] Confirm no timer/DMA interrupt registration conflict.
- [ ] Confirm 24-byte record alignment and paired channels across repeated DMA rearming.
- [ ] Check PL FIFO/backpressure behavior and whether any upstream records are discarded.
- [ ] Exercise stop/restart and frequency retuning; measure FIFO/FIR settling and determine a valid metadata boundary.
- [ ] Sustain target rate while recording; inspect queue occupancy, fault status, receiver counts, and disk rate.
- [ ] Test slow receiver/disconnect: error is reported and old data is never called live.
- [ ] Compare recorded raw records with known lab signals and UART decoding.
- [ ] Establish physical sensor magnitude/phase calibration before claiming current/power accuracy.

## Validation performed in this environment

Five Python tests cover fragmented TCP input, negative phase decoding, corrupt framing, block continuity, exact CSV record counts, truncation, explicit sensor scaling, and end-to-end simulator → bridge → HTTP export including frequency changes and disconnect detection. Firmware has a host GCC syntax check against the uploaded BSP headers, not an ARM compile/link or board run. Hardware timing, cache behavior, sustained throughput, PL FIFO transitions, and actual network/DMA interrupt coexistence remain unverified.

Run the software checks:

```bash
python3 -m unittest discover -s tests -v
```

## Provenance

Retained hardware-specific calibration, DDS, interrupt wrapper, timer-platform and Vitis build/template files came from the supplied josh-branch archive. Their original license notices remain. Web assets came from the supplied cj-branch archive and were adapted. New ring/network/bridge/protocol/simulator/test code implements the proposed integration. Original archives are untouched.

## GUI update: 3-second measurement statistics (Dec 9, 2026)

The **live** readouts are unchanged: the browser polls every 250 ms, and
existing complex-power averaging still uses the configured 1-second window.
Each completed, **nonoverlapping 3-second window of settled acquisition data**
now provides the mean and **population variance** of the following calibrated
per-record measurements beside the corresponding GUI reading:

- Voltage RMS: mean V, variance V².
- Current RMS: mean A, variance A².
- Voltage-minus-current phase: circular/wrap-aware mean degrees and variance deg².
- Real power: mean W and variance W², calculated from each record's
  `Vrms * Irms * cos(phase)` (not the variance of the 4 Hz GUI readout).

These statistics use the same nominally 5,000 records/s subsampling as the
existing 1-second complex-power calculation. They reset on run or frequency
changes and exclude firmware settling-marked frames. The last completed
3-second summary stays visible until another window completes. Statistics are
unavailable if voltage/current scaling is missing. This is **measurement
variability**, not calibration uncertainty or an accuracy specification.

Only the host bridge and GUI were updated; firmware, FPGA RTL, acquisition
protocol, binary capture and CSV export fields were not modified.
