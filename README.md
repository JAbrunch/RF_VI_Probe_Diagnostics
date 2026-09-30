# RF Voltage and Current Measurement System

Senior design project for FPGA-based acquisition and digital signal processing of RF voltage and current measurements.

The system is being developed as a two-channel RF measurement platform for simultaneous voltage and current sensing, with emphasis on preserving relative phase between channels.

## Hardware Platform

- **FPGA / SoC:** Digilent Eclypse Z7
- **ADC:** Digilent Zmod Digitizer 1430-125
- **ADC resolution:** 14-bit, dual-channel simultaneous sampling
- **Sample rate:** 100 MS/s
- **Target signal band:** 4–8 MHz
- **Processing platform:** Zynq-7000 programmable logic + ARM processing system

## Current FPGA Signal Chain

```text
Zmod ADC
   ↓
Channel Unpacking
   ↓
Shared DDS / NCO
   ↓
I/Q Mixer
   ↓
Low-Pass FIR / Decimation
   ↓
CORDIC Magnitude / Phase
   ↓
AXI Stream Packetizer
   ↓
Asynchronous AXI Stream FIFO
   ↓
AXI DMA
   ↓
Zynq PS DDR
   ↓
ARM Processing System
```

The DSP chain uses a shared NCO so that voltage and current measurements remain phase coherent.

## Current Status

### FPGA DSP

- Zmod ADC initialization and 100 MS/s acquisition verified
- Dual ADC channel unpacking implemented
- Shared DDS/NCO and signed I/Q mixer integrated
- Mixer verified against MATLAB golden vectors
- 67-tap FIR integrated with decimation by 10
- FIR verified against MATLAB in simulation and hardware
- CORDIC magnitude and phase extraction integrated and verified

### AXI Stream and DMA

- Custom AXI Stream packetizer implemented
- Asynchronous AXI Stream FIFO integrated between ADC and PS clock domains
- 96-bit CORDIC output converted to 128-bit DMA stream
- AXI DMA S2MM transfers into PS DDR verified
- Current packet size configured for 4,096 processed samples
- Large-block DDR capture and UART readback verified

### ARM Processing

- 12-byte CORDIC result records decoded from DDR
- 48-bit magnitude reconstruction verified
- Signed 48-bit phase reconstruction and sign extension verified
- Function-generator testing produced stable magnitude and phase measurements
- UART output verified at 115200 baud

A 64-byte packet-boundary offset is currently present in the DMA capture path. The issue has been characterized and software record alignment is working for testing.

## Verification Approach

The signal-processing chain is validated using:

- MATLAB bit-true reference models
- Behavioral simulation
- Vivado ILA captures
- Hardware/software comparison
- ARM-side DDR readback through AXI DMA

## Current Development Focus

- Convert raw magnitude and phase values into calibrated measurements
- Extend the DSP path to both voltage and current channels
- Compute relative voltage/current phase
- Increase decimation as needed to reduce output data rate
- Add voltage/current sensor calibration
- Implement continuous acquisition and Ethernet output

## Final System Goal

```text
RF Voltage Sensor ──┐
                    ├── Zmod ADC
RF Current Sensor ──┘
                         ↓
                 FPGA DSP Processing
                         ↓
            V Magnitude / I Magnitude
                 Relative Phase
                         ↓
                      AXI DMA
                         ↓
                       DDR
                         ↓
                    ARM / Zynq PS
                         ↓
                      Ethernet
                         ↓
                     Host PC
```

The final system will provide synchronized voltage and current measurements for approximately 4–8 MHz RF signals, with relative phase preservation as a primary design requirement.
