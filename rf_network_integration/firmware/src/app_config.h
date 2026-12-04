#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "xil_types.h"

#define RX_LENGTH      98304U
#define PS_DECIMATION_FACTOR 20U
#define INPUT_RECORDS (RX_LENGTH / RECORD_BYTES)
#define TX_RECORDS_MAX ((INPUT_RECORDS + PS_DECIMATION_FACTOR - 1U) / PS_DECIMATION_FACTOR)

// Maximum wait for one DMA transfer or a pending STOP
#ifndef DMA_STALL_TIMEOUT_MS
#define DMA_STALL_TIMEOUT_MS 3000U
#endif
#define DMA_STOP_TIMEOUT_MS  2000U

#define RECORD_BYTES   24U
#define CURRENT_OFFSET 0U
#define VOLTAGE_OFFSET 12U
#define PRINT_RECORDS  5U

#define STREAM_GATE_OFFSET 0x0U
#define DDS_PINC_OFFSET    0x8U

#define DDS_CLOCK_HZ     100000000U
#define DDS_PHASE_WIDTH  28U
#define DDS_TEST_FREQ_HZ 4000000U

// Accepted DDS range: 1 Hz up to just below Nyquist of the 100 MHz DDS clock.
// The probe is designed and characterised for 4-8 MHz; other frequencies are
// allowed for testing only (host/protocol.py INTENDED_FREQUENCY_HZ).
#define DDS_MIN_FREQ_HZ  1U
#define DDS_MAX_FREQ_HZ  49999999U

#define FIR2_GAIN             0.9999523162841797
#define FIR3_GAIN             0.4999713897705078
#define MAG_PER_ADC_PEAK_CODE 2375291424.0
#define PHASE_SCALE           35184372088832.0
#define CHANNEL_SKEW_SECONDS  9.93e-9

#define ZMOD_THEORETICAL_RANGE   1.086
#define ADC_IDEAL_CODES_PER_VOLT 8192.0

#define ZMOD_I2C_ADDR_A          0x30
#define ZMOD_I2C_ADDR_B          0x31
#define ZMOD_FACTORY_MAGIC_ADDR  0x8100
#define ZMOD_FACTORY_MAGIC_VALUE 0xDD
#define ZMOD_FREQ_100MHZ_ADDR    0x8108
#define ZMOD_CH1_GAIN_100_ADDR   0x813F
#define ZMOD_CH1_OFFSET_100_ADDR 0x8143
#define ZMOD_CH2_GAIN_100_ADDR   0x8147
#define ZMOD_CH2_OFFSET_100_ADDR 0x814B
#define IIC_SCLK_RATE            100000U
#define ZYNQ_PS_I2C1_BASEADDR    0xE0005000U

#endif
