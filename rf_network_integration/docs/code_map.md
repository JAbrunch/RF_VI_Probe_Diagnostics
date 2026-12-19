# RF implementation: where to find things

Start with `firmware/src/main.c` for the board application and `host/bridge.py` for the laptop application. This map describes the CJ branch package, not the standalone port-7 echo test.

## Board firmware

| Question | File and entry point |
|---|---|
| What starts first? | main.c: initialize_system() initializes Ethernet, DMA, calibration, and DDS. |
| What happens repeatedly? | main.c: main() polls Ethernet, handles disconnect/commands, then calls service_capture(). |
| What commands are accepted? | main.c: handle_command() dispatches STATUS, STOP, START, SET_FREQUENCY. |
| What prevents invalid starts? | main.c: start_capture() checks the receiver, pending capture/transmission, and sticky faults. |
| How is frequency changed? | main.c: set_frequency() checks 4–8 MHz and requires capture to stop/drain; dds_control.c programs PINC. |
| Where is the response JSON? | main.c: reply_status(). Field names and error strings are unchanged. |
| What goes in a data frame? | main.c: make_header() encodes the unchanged 64-byte RVI1 header; capture_ring.c owns the payload. |
| Who owns the DMA buffers? | capture_ring.c: ISR publishes completed slots; capture_peek() exposes a completed slot; capture_release() frees it after TCP copying. |
| Where are ports and static IP set? | rf_network.c: rf_network_init(): 192.168.1.10, control 7000, data 7001. |
| How are commands received? | rf_network.c: control_rx() assembles lines; rf_control_take() delivers one to main(). |
| How is large data transmitted? | rf_network.c: rf_send_block() retains an offset across calls, copying at most 4096 bytes per pass. |
| Where are hardware/scaling constants? | app_config.h: DMA length, 24-byte record layout, DDS clock/register offsets, calibration constants. |
| Where is factory calibration read? | zmod_calibration.c: zmod_read_factory_calibration(); main.c stores gain factors in frame metadata. |
| Where are timer and interrupt hooks? | platform.c and interrupts.c. Their executable logic is preserved. |

## Laptop and GUI

| Responsibility | File / function |
|---|---|
| TCP command requests | host/bridge.py: Board.command() |
| Receive and record binary data | host/bridge.py: Recorder.receive() |
| Stop, drain, verify counts | host/bridge.py: Recorder.stop_and_verify() |
| Frequency control operation | host/bridge.py: Recorder.set_frequency() |
| HTTP endpoints | host/bridge.py: handler_for() |
| Decode raw records, scale measurements, correct phase | host/protocol.py: decode_record() |
| Framing and sequence validation | host/protocol.py: parse_header(), Continuity |
| CSV export | host/export_csv.py |
| Browser frequency submission | host/web/app.js: POST /api/frequency |
| Board-free tests | host/simulator.py and tests/ |

Frequency control already exists: browser → POST /api/frequency → Recorder.set_frequency() → Board.command() → firmware handle_command() → set_frequency() → dds_set_frequency(). The host stops and drains before changing frequency, then restarts if needed. Register readback is not an independent RF frequency measurement.

## Style used for this refactor

PA1 is the formatting reference: same-line opening braces, four-space indentation, short `//` explanations, and `/*-----------------------------------------------*/` separators between major sections. Expand compact multi-statement lines and use braces around branches. Preserve vendor license notices. The firmware-local `.clang-format` records the mechanical formatting choices (InsertBraces requires a supporting clang-format version).

## Behavior preserved

- TCP control/data ports 7000/7001, command text and JSON replies.
- Paired 24-byte records: current first, voltage second; 4096 pairs per DMA block.
- 100,000 nominal paired records/s; no additional decimation in this patch.
- Frame layout, calibration calculations, 4–8 MHz limits, initial 6.5 MHz setting.
- Four settling blocks, stop/drain rules, fault handling, IRQ/cache operations, TCP copy ownership.
- Host Python, browser assets, PL, build source lists, and hardware artifacts.

The uploaded code was already divided into capture/network/DDS/calibration files. This pass makes those files and main.c easier to read rather than adding a new framework or moving every helper into a separate file.

## Next changes, separate from this refactor

Josh's 5 kSps request is a behavior change. With this paired format, 30 seconds at 100 k pairs/s is 72 MB of binary payload; at 5 k pairs/s it is 3.6 MB, excluding headers and CSV formatting. Confirm measurement bandwidth and decimation semantics before implementation. Preserve phase wrapping and capture continuity metadata.
