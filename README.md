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
Zmod ADC CH1 Voltage ─→ I/Q Mixer ─→ FIR /10 ─→ FIR /10 ─→ FIR /10 ─→ CORDIC ─┐
                                                                               ├→ AXI Stream Packetizer
Zmod ADC CH2 Current ─→ I/Q Mixer ─→ FIR /10 ─→ FIR /10 ─→ FIR /10 ─→ CORDIC ─┘
                                      ↑
                               Shared DDS / NCO
                                         ↓
                              192-bit V/I Record
                                         ↓
                          Asynchronous AXI Stream FIFO
                                         ↓
                     192-bit → 128-bit Width Conversion
                                         ↓
                                     AXI DMA
                                         ↓
                                    PS DDR
                                         ↓
                               ARM Processing System
```

The voltage and current channels use a shared DDS/NCO so that digital downconversion remains coherent between channels.

The three-stage FIR chain provides a total decimation factor of 1000, reducing the processed sample rate from 100 MS/s to approximately 100 kS/s per channel.

## Current Status

### ADC and Clocking

- Zmod clock-generator initialization verified
- ADC initialization and acquisition verified
- DCO PLL lock verified
- 100 MS/s ADC clock domain verified
- Dual ADC channel unpacking implemented
- AXI Stream valid/ready behavior verified

### Digital Downconversion

- Shared DDS/NCO integrated for both channels
- DDS phase increment is programmable at runtime from the ARM processor
- Supported operating-frequency range currently targets 4–8 MHz
- Signed I/Q mixers implemented for voltage and current channels
- Mixer operation previously verified against MATLAB golden vectors

### FIR Filtering and Decimation

- Three cascaded FIR stages implemented per channel
- Each FIR stage performs decimation by 10
- Total decimation factor: 1000
- Final processed sample rate: approximately 100 kS/s
- Voltage and current FIR chains use matched configurations and latency
- FIR coefficient quantization and FPGA behavior previously verified against MATLAB and ILA captures

### Magnitude and Phase Extraction

- Vivado CORDIC blocks integrated in Translate/vectoring mode
- Separate CORDIC processing for voltage and current channels
- Each channel produces:
  - 48-bit magnitude
  - 48-bit phase
- Each processed channel record is therefore 96 bits
- Voltage and current records are combined into a 192-bit AXI Stream word

CORDIC behavior has been verified against MATLAB reference calculations with near bit-exact agreement.

### Voltage / Current Phase Alignment

Relative voltage-current phase preservation is a primary system requirement.

Same-signal testing across both Zmod ADC channels identified a deterministic channel-to-channel phase offset corresponding to approximately:

```text
9.93 ns
```

The measured phase offset scales linearly with frequency:

```text
4 MHz → approximately 14.3°
5 MHz → approximately 17.9°
6 MHz → approximately 21.4°
8 MHz → approximately 28.6°
```

This behavior is consistent with approximately one 100 MHz sample period of relative channel delay.

ARM software applies a frequency-dependent correction to the measured voltage-current phase difference:

```text
corrected phase =
raw V-I phase - channel skew correction
```

Same-signal testing at 6 MHz has produced corrected V-I phase measurements near 0°.

### AXI Stream Packetization and Clock-Domain Crossing

- Custom dual-channel AXI Stream packetizer implemented
- Each record contains:
  - 96-bit voltage CORDIC output
  - 96-bit current CORDIC output
- Combined record width: 192 bits
- Packet length currently configured for 4096 voltage/current sample pairs
- Asynchronous AXI4-Stream FIFO provides clock-domain crossing between:
  - ADC DCO / DSP clock domain
  - Zynq PS FCLK0 / DMA clock domain
- AXI Stream Data Width Converter converts:
  - 192-bit DSP records
  - to 128-bit DMA stream beats
- Packet data and TLAST behavior have been verified through the FPGA datapath

### DMA and Processing-System Interface

- AXI DMA configured for S2MM transfers into PS DDR
- DMA control path implemented through PS M_AXI_GP0
- DMA DDR write path implemented through PS S_AXI_HP0
- Bare-metal Vitis application runs on `ps7_cortexa9_0`
- ARM-side DMA initialization and DDR readback verified
- Current capture size:

```text
4096 records × 24 bytes = 98,304 bytes
```

- Full 98,304-byte DMA transfers have been successfully completed
- ARM software decodes the packed voltage and current CORDIC records
- Cache maintenance is performed around DMA receive buffers

### Runtime DDS Frequency Control

The DDS phase increment is no longer fixed at synthesis time.

A custom AXI Stream configuration bridge accepts a 32-bit phase increment value from AXI GPIO and sends it to the DDS configuration interface.

The ARM can therefore change the operating frequency without regenerating the FPGA bitstream.

For the current 28-bit DDS phase accumulator:

```text
PINC = round(frequency / 100 MHz × 2^28)
```

Example values:

```text
4 MHz → 0x00A3D70A
5 MHz → 0x00CCCCCD
6 MHz → 0x00F5C28F
7 MHz → 0x011EB852
8 MHz → 0x0147AE14
```

UART-based runtime frequency entry is currently being used for development. The final system will allow the operating frequency to be controlled through the host interface.

### Zmod Factory Calibration

Factory ADC calibration coefficients are read from the Zmod Digitizer through the Zynq PS I2C interface.

Calibration is applied in ARM software after FPGA signal processing.

Testing with the same approximately 200 mVpp input applied to both channels produced closely matched calibrated voltage measurements.

## ARM Software Structure

The bare-metal software has been separated into functional modules:

```text
main.c
app_config.h
dds_control.c / .h
dma_capture.c / .h
dsp_processing.c / .h
zmod_calibration.c / .h
```

Responsibilities include:

- DDS frequency configuration
- AXI DMA control
- CORDIC data unpacking
- voltage/current calibration
- relative phase calculation
- channel-skew correction
- Zmod factory calibration access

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
- - Current processed sample rate is approximately 100 kSps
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
- The current-sensor channel is intentionally shown as pending until the second FPGA measurement path is integrated
- Frontend is structured so simulated values can later be replaced by live PS data through an HTTP endpoint such as:
  - `GET /api/measurements`
- Operating-frequency control is planned to use an HTTP request such as:
  - `POST /api/frequency`
- Final browser interface will remain separate from the FPGA DSP and ARM calibration logic
- The ARM will provide already-converted/calibrated measurement values to the browser rather than exposing raw FPGA fixed-point processing directly

## Verification Approach

The FPGA signal-processing chain is being validated stage-by-stage using:

- MATLAB bit-true reference models
- generated test vectors
- behavioral simulation
- Vivado Integrated Logic Analyzer captures
- hardware/software comparison scripts
- ARM-side DDR readback
- same-signal dual-channel phase testing
- frequency sweeps across the 4–8 MHz operating range

Validation scripts, test vectors, hardware captures, and analysis results are maintained in the repository.

## Current Development Focus

- Convert DMA acquisition from one-shot capture behavior to continuous buffered acquisition
- Implement ping-pong or ring-buffered DDR storage
- Maintain a continuously updated set of recent voltage/current measurements
- Support live phase-difference visualization
- Integrate Ethernet communication and host-side web interface
- Allow operating frequency to be changed through the host GUI
- Continue characterization of voltage and current sensor hardware
- Integrate and calibrate the physical capacitive voltage sensor and Rogowski current sensor

## Planned Continuous Acquisition Architecture

```text
RF Voltage Sensor ──┐
                    ├── Zmod ADC
RF Current Sensor ──┘
                         ↓
                  FPGA DDC / Filtering
                         ↓
                Magnitude / Phase CORDIC
                         ↓
                  AXI Stream FIFO
                         ↓
                      AXI DMA
                         ↓
                DDR Ping-Pong / Ring Buffer
                         ↓
                    ARM / Zynq PS
                         ↓
                 Calibration / Phase
                         ↓
                      Ethernet
                         ↓
                 Host Web Interface
                         ↓
             Live Voltage / Current / Phase
```

The FPGA and DMA acquisition path will operate continuously. The ARM processor will maintain the newest processed measurements in memory while the host GUI periodically retrieves data for live visualization.

## Final System Goal

The final system will provide synchronized voltage and current measurements for approximately 4–8 MHz RF signals with:

- simultaneous voltage and current acquisition
- coherent digital downconversion
- calibrated magnitude measurements
- corrected relative voltage-current phase
- runtime-selectable operating frequency
- continuous acquisition
- Ethernet communication
- live host-side visualization

Preservation and characterization of relative voltage-current phase is a primary design requirement.
