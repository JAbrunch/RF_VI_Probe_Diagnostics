# RF Voltage and Current Measurement System

Senior design project for FPGA-based acquisition and digital signal processing of RF voltage and current measurements.

## Hardware Platform

- **FPGA / SoC:** Digilent Eclypse Z7
- **ADC:** Zmod Digitizer 1430-125
- **ADC resolution:** 14-bit, dual-channel simultaneous sampling
- **Sample rate:** 100 MS/s
- **Target signal band:** 4–8 MHz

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
Low-Pass FIR
   ↓
[Further baseband processing in development]
```

## Current Status

- Zmod clock-generator initialization verified
- ADC initialization and acquisition verified
- DCO PLL lock verified
- 100 MS/s ADC clock domain verified
- AXI Stream valid/ready behavior verified
- Dual ADC channel unpacking implemented
- DDS/NCO generation integrated
- Signed I/Q mixer implemented
- Mixer verified against MATLAB golden vectors
  - 4,000 / 4,000 samples matched in behavioral simulation
- 67-tap low-pass FIR integrated using Vivado FIR Compiler
- FIR coefficient quantization verified against generated Vivado coefficient data
- FIR verified against a bit-true MATLAB model
  - 4,000 / 4,000 samples matched in behavioral simulation
- FIR verified on implemented FPGA hardware using ILA capture
  - 914 / 914 comparable samples matched exactly
  - Maximum integer error: 0
  - Measured FIR implementation latency: 44 clock cycles
- MATLAB validation scripts, test vectors, hardware captures, and validation plots maintained in the repository

## Next Steps

- Implement baseband decimation
- Add voltage/current channel calibration
- Extract magnitude and phase
- Package processed measurements for transfer to the Zynq processing system
- Implement PS-side data handling and Ethernet communication
- Integrate and calibrate the physical voltage and current sensors
