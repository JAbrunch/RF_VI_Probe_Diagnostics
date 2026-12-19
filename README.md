# RF Voltage and Current Measurement System

Senior design project developed for General Atomics and the DIII-D National Fusion Facility.

The system implements FPGA-based acquisition and digital signal processing for simultaneous RF voltage and current measurements, with an emphasis on preserving relative phase between measurement channels.

## Hardware Platform

- FPGA / SoC: Digilent Eclypse Z7
- ADC: Digilent Zmod Digitizer 1430-125
- ADC resolution: 14-bit dual-channel sampling
- Acquisition rate: 100 MS/s
- Operating frequency range: 4–8 MHz
- Processing platform: Zynq-7000 FPGA and ARM Cortex-A9
- Voltage sensor: Capacitive voltage sensor
- Current sensor: PCB Rogowski coil

## System Architecture

```text
RF Voltage Sensor ──┐
                    ├── Zmod ADC
RF Current Sensor ──┘
                         │
                         ▼
                 FPGA Signal Processing
                 ┌────────────────────┐
                 │ Shared DDS / NCO   │
                 │ I/Q Demodulation   │
                 │ FIR / Decimation   │
                 │ CORDIC Mag / Phase │
                 └────────────────────┘
                         │
                         ▼
                 AXI Stream Packetizer
                         │
                 Asynchronous FIFO
                         │
                       AXI DMA
                         │
                        DDR
                         │
                  ARM Cortex-A9
                         │
                      Ethernet
                         │
                 Host Application / GUI
```

## FPGA Signal Processing

- Coherent dual-channel digital downconversion
- Runtime-programmable shared DDS/NCO
- Signed I/Q mixing
- Cascaded FIR filtering and decimation
- CORDIC magnitude and phase extraction
- Custom AXI Stream packetization
- Asynchronous clock-domain crossing
- DMA transfers into processing-system DDR

## Firmware and Host Software

- Bare-metal ARM firmware developed using Vitis
- Interrupt-driven DMA acquisition
- Buffered measurement capture
- Runtime frequency control
- Voltage and current sensor calibration
- Relative phase correction
- Ethernet communication
- Python host application
- Browser-based measurement dashboard
- Power calculations and three-second measurement statistics
- Measurement data export

## Repository Structure

| Directory | Description |
|---|---|
| `vi_probe_diagnostics.srcs/` | FPGA RTL, block design, IP configurations and constraints |
| `vi_probe_diagnostics.xpr` | Vivado project |
| `rf_network_integration/` | Final integrated firmware and host application |
| `rf_network_integration/firmware/` | ARM firmware |
| `rf_network_integration/hardware/` | Exported XSA hardware platform |
| `rf_network_integration/host/` | Python host application and web GUI |
| `rf_network_integration/vitis/` | Vitis workspace configuration |
| `rf_network_integration/tests/` | Firmware and software verification |
| `rf_network_integration/tools/` | Build and deployment utilities |
| `rf_network_integration/docs/` | Technical documentation |
| `matlab/` | DSP reference models and validation |
| `software/` | Earlier firmware development |
| `pl/` | Earlier programmable logic development |
| `ps/` | Earlier processing-system development |

## Setup and Operation

See the [integration project README](rf_network_integration/README.md)
for detailed build instructions, hardware configuration and GUI operation.

Additional documentation:

- [System Architecture](rf_network_integration/docs/architecture.md)
- [Communication Protocol](rf_network_integration/docs/protocol.md)
- [Source Code Map](rf_network_integration/docs/code_map.md)

Git LFS is required to retrieve the exported hardware platform files.

```bash
git lfs install
git lfs pull
```

## Verification

The system was developed and evaluated using:

- MATLAB reference models
- RTL behavioral simulation
- Vivado Integrated Logic Analyzer captures
- FPGA and ARM hardware testing
- Dual-channel phase characterization
- Frequency sweeps across the operating band
- Sensor calibration
- Firmware and host software tests

## Acknowledgements

Developed as a senior design project at San Diego State University
in collaboration with General Atomics and the DIII-D National Fusion Facility.