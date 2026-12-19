# RVI1 v1 wire protocol

Two TCP connections: board port 7000 is command/response, port 7001 publishes binary frames. All binary fields are little-endian, with no C-struct padding. `main.c` writes offsets explicitly; `protocol.py` uses `<4sHHIIQQIIIIIIII`.

| Offset | Width | Meaning |
|---:|---:|---|
| 0 | 4 | ASCII RVI1 |
| 4 | 2 | Protocol version = 1 |
| 6 | 2 | Frame kind = 1, raw paired CORDIC records |
| 8 | 4 | Payload bytes = record count × 24 |
| 12 | 4 | Run ID, incremented on START, resets on application reboot |
| 16 | 8 | Zero-based block sequence within run |
| 24 | 8 | First processed record index within run |
| 32 | 4 | Configured DDS frequency, Hz |
| 36 | 4 | Paired record count, currently 4096 |
| 40 | 4 | Flags: bit 0 factory gain valid; bit 1 potentially settling; bit 2 acquisition fault |
| 44 | 4 | Fault: 0 none, 1 ring capacity exhausted, 2 DMA error |
| 48 | 4 | Voltage-channel ADC factory gain factor × 1e9 |
| 52 | 4 | Current-channel ADC factory gain factor × 1e9 |
| 56 | 4 | Nominal paired record rate, currently 100000/s |
| 60 | 4 | Reserved, must be zero |

Fractional-Hz simulation records use header version 2. Offset 32 holds whole hertz and offset 60 holds the fractional remainder in microhertz (1–999999). Whole-Hz simulation records and board records use version 1. CSV expresses both versions in hertz.

Each payload record is current magnitude uint48, current phase int48, voltage magnitude uint48, voltage phase int48. Magnitudes remain raw CORDIC codes. The protocol does not carry hardware acquisition timestamps, individual hardware sample counters, or sensor calibration factors. Nominal record timing and firmware-generated continuity counters do not detect upstream sample loss.

Command examples:

```text
1 STATUS
2 START
3 STOP
4 SET_FREQUENCY 6500000
```

Every request ends in newline and receives a newline-terminated JSON response with matching numeric `id` and Boolean `ok`. STOP acknowledgment means the request was accepted; poll STATUS and drain data to verify actual completion. SET_FREQUENCY is rejected unless stopped and drained. The Python bridge orchestrates stop/drain/set/restart for the GUI.

There is one outstanding command per connection. Oversized/pipelined command input closes the control connection. Data reception must accumulate arbitrary TCP fragments; TCP receive boundaries are unrelated to frames.

Every START marks a new run. A data disconnect does not support resume: the bridge ends the recording and firmware latches incomplete state. Restart both applications after inspection. Record a firmware/application version with experiments; protocol version 1 fixes the inherited DSP scaling constants in `protocol.py`.
