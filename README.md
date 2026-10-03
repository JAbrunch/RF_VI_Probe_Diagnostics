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
Low-Pass FIR
   ↓
Decimate by 10
   ↓
CORDIC Magnitude / Phase
   ↓
AXI Stream Packetizer
   ↓
Asynchronous AXI Stream FIFO
   ↓
96-bit → 128-bit AXI Stream Width Conversion
   ↓
AXI DMA
   ↓
Zynq PS DDR
   ↓
ARM Processing System
```

The DSP chain currently uses a shared NCO so that I/Q generation remains coherent between measurement channels.

## Current Status

### ADC and Clocking

- Zmod clock-generator initialization verified
- ADC initialization and acquisition verified
- DCO PLL lock verified
- 100 MS/s ADC clock domain verified
- Dual ADC channel unpacking implemented
- AXI Stream valid/ready behavior verified

### Digital Downconversion

- Shared DDS/NCO integrated
- Signed I/Q mixer implemented
- Mixer verified against MATLAB golden vectors
  - 4,000 / 4,000 samples matched in behavioral simulation

### FIR Filtering and Decimation

- 67-tap low-pass FIR integrated using Vivado FIR Compiler
- FIR configured for decimation by 10
- FIR coefficient quantization verified against generated Vivado coefficient data
- FIR verified against a bit-true MATLAB model
  - 4,000 / 4,000 samples matched in behavioral simulation
- FIR verified on implemented FPGA hardware using ILA capture
  - 914 / 914 comparable samples matched exactly
  - Maximum integer error: 0

### Magnitude and Phase Extraction

- Vivado CORDIC integrated in Translate/vectoring mode
- 46-bit signed I/Q data converted to 48-bit magnitude and phase outputs
- CORDIC verified against MATLAB reference calculations
- Hardware output demonstrated near bit-exact agreement with MATLAB
  - Magnitude error below approximately 1 output code
  - Phase error on the order of CORDIC output quantization

### AXI Stream Packetization and Clock-Domain Crossing

- Custom AXI Stream packetizer implemented
- Packet length currently configured for 16 processed samples
- Packetizer verified under:
  - Normal transfers
  - TVALID gaps
  - TREADY backpressure
  - Mid-packet stalls
  - TLAST stalls
- Asynchronous AXI4-Stream FIFO integrated between:
  - ADC DCO clock domain
  - Zynq PS FCLK0 clock domain
- FIFO hardware behavior verified using ILA
- Packet data and TLAST preservation verified across the clock-domain crossing

### DMA and Processing-System Interface

- AXI4-Stream Data Width Converter integrated
  - 96-bit DSP stream converted to 128-bit DMA stream
- AXI DMA configured for S2MM transfers into PS DDR
- DMA control path implemented through PS M_AXI_GP0
- DMA DDR write path implemented through PS S_AXI_HP0
- Bare-metal Vitis application created for `ps7_cortexa9_0`
- AXI DMA initialization verified from the ARM processor
- S2MM transfer and DDR readback verified
- ARM-side cache invalidation implemented before reading DMA receive data
- UART output from the ARM verified at 115200 baud

A current startup synchronization issue has also been identified and characterized: the AXI DMA S2MM interface can accept several stream beats before the receive transfer is armed, causing the first software-triggered capture to begin partway through a packet. The current test records 128 bytes of a 192-byte packet, matching the expected four-beat startup offset on the 128-bit DMA interface.

### Processing-System Software and Web Interface

- PS-side software development is being performed on the Zynq ARM Cortex-A9 using Vitis
- Current ARM-side reference application is located under `software/dma_test`
- Current DMA receive format for the validated single-channel path:
  - 96 bits per processed sample
  - Bytes 0–5: 48-bit magnitude
  - Bytes 6–11: 48-bit phase
- DMA receive data is stored in PS DDR and read by the ARM application
- ARM-side unpacking of the 48-bit magnitude and phase values is implemented
- ARM-side ADC conversion and factory calibration are implemented
- Current calibrated single-channel output includes:
  - ADC peak raw value
  - ADC peak calibrated value
  - Peak voltage
  - Peak-to-peak voltage
  - RMS voltage
  - Phase in degrees
- Current processed sample rate is approximately 100 kSps after three cascaded 10× decimation stages
- Current frontend prototype is implemented under `ps/web`
- Frontend is currently tested using simulated measurement data
- Web interface currently provides:
  - Operating-frequency entry with 4–8 MHz validation
  - Voltage measurement display
  - Peak voltage
  - Peak-to-peak voltage
  - RMS voltage
  - Phase
  - Raw magnitude and phase debug values
  - ADC raw and calibrated debug values
  - Current DMA sample format and sample-rate information
- Current channel is intentionally shown as pending until the second FPGA measurement path is integrated
- Frontend is structured so simulated values can later be replaced by live PS data through an HTTP endpoint such as:
  - `GET /api/measurements`
- Operating-frequency control is planned to use an HTTP request such as:
  - `POST /api/frequency`
- Final browser interface will remain separate from the FPGA DSP and ARM calibration logic
- The ARM will provide already-converted/calibrated measurement values to the browser rather than exposing raw FPGA fixed-point processing directly

## Verification Approach

The FPGA signal-processing chain is being validated stage-by-stage using:

- MATLAB bit-true reference models
- Generated test vectors
- Behavioral simulation
- Vivado Integrated Logic Analyzer captures
- Hardware/software comparison scripts
- ARM-side DDR readback through AXI DMA

Validation scripts, test vectors, hardware captures, and analysis results are maintained in the repository.

## Current Development Focus

- Resolve DMA / AXI Stream packet-boundary synchronization
- Complete clean 192-byte packet transfers into PS DDR
- Expand the FIR/DSP datapath to process both voltage and current channels simultaneously
- Maintain matched processing latency between voltage and current paths
- Decode magnitude and phase measurements in ARM software
- Implement continuous or buffered DMA acquisition
- Add voltage/current calibration
- Implement Ethernet communication to the host PC
- Integrate and calibrate the physical voltage and current sensors

## Final System Goal

```text
RF Voltage Sensor ──┐
                    ├── Zmod ADC
RF Current Sensor ──┘
                         ↓
                 FPGA DSP Processing
                         ↓
                 Magnitude / Phase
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
