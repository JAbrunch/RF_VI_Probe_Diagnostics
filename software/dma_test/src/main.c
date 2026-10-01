#include "xaxidma.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xstatus.h"
#include "xaxidma_hw.h"
#include "xil_cache.h"
#include "xil_io.h"


// ============================================================
// Configuration
// ============================================================

// 4096 samples × 12 bytes/sample
#define RX_LENGTH       49152
#define DMA_TIMEOUT     100000000U


// ============================================================
// Nominal DSP Calibration Constants
// ============================================================
//
// Existing verified digital scaling:
//
//   Mraw ≈
//       4
//       × (2046 / 2)
//       × 580472
//       × FIR2_GAIN
//       × FIR3_GAIN
//       × ADC_peak_codes
//
// FIR2 and FIR3 were designed for unity gain.
//
// We can update these later if the exact Vivado-quantized
// coefficient sums differ slightly from 1.0.
// ============================================================

#define FIR2_GAIN               1.0
#define FIR3_GAIN               1.0

#define MAG_PER_ADC_PEAK_CODE   2375291424.0

// Zmod ±1 V nominal range:
//
// +1 V ≈ +8192 ADC codes
// -1 V ≈ -8192 ADC codes
//
#define ADC_CODES_PER_VOLT      8192.0

// CORDIC phase:
// degrees = raw_phase / 2^45 × 180
#define PHASE_SCALE             35184372088832.0   // 2^45


XAxiDma AxiDma;

u8 RxBuffer[RX_LENGTH] __attribute__((aligned(64)));


// ============================================================
// Calibrated Result
// ============================================================

typedef struct {

    // ADC peak amplitude in milli-codes
    // Example:
    // 819200 = 819.200 ADC codes
    u32 adc_peak_mcodes;

    // Voltage values in microvolts
    u32 vpeak_uV;
    u32 vpp_uV;
    u32 vrms_uV;

    // Phase in milli-degrees
    // Example:
    // -154250 = -154.250 degrees
    s32 phase_mdeg;

} calibrated_sample_t;


// ============================================================
// Unpack One 12-Byte CORDIC Record
//
// bytes 0..5  = unsigned 48-bit magnitude
// bytes 6..11 = signed 48-bit phase
// ============================================================

void unpack(
    const u8 *sample,
    u64 *raw_magnitude,
    s64 *raw_phase
)
{
    u64 phase_temp = 0;

    *raw_magnitude =
          (u64)sample[0]
        | ((u64)sample[1]  << 8)
        | ((u64)sample[2]  << 16)
        | ((u64)sample[3]  << 24)
        | ((u64)sample[4]  << 32)
        | ((u64)sample[5]  << 40);

    phase_temp =
          (u64)sample[6]
        | ((u64)sample[7]  << 8)
        | ((u64)sample[8]  << 16)
        | ((u64)sample[9]  << 24)
        | ((u64)sample[10] << 32)
        | ((u64)sample[11] << 40);

    // Sign extend signed 48-bit phase to signed 64-bit
    if (phase_temp & (1ULL << 47)) {
        phase_temp |= 0xFFFF000000000000ULL;
    }

    *raw_phase = (s64)phase_temp;
}


// ============================================================
// Apply Nominal Digital Calibration
// ============================================================

void calibrate(
    u64 raw_magnitude,
    s64 raw_phase,
    calibrated_sample_t *result
)
{
    double combined_fir_gain =
        FIR2_GAIN * FIR3_GAIN;

    double adc_peak_codes =
        (double)raw_magnitude /
        (MAG_PER_ADC_PEAK_CODE * combined_fir_gain);

    double vpeak =
        adc_peak_codes /
        ADC_CODES_PER_VOLT;

    double vpp =
        2.0 * vpeak;

    double vrms =
        vpeak * 0.7071067811865475;

    double phase_deg =
        ((double)raw_phase / PHASE_SCALE) * 180.0;


    // Store scaled integers so xil_printf doesn't need %f

    result->adc_peak_mcodes =
        (u32)(adc_peak_codes * 1000.0 + 0.5);

    result->vpeak_uV =
        (u32)(vpeak * 1000000.0 + 0.5);

    result->vpp_uV =
        (u32)(vpp * 1000000.0 + 0.5);

    result->vrms_uV =
        (u32)(vrms * 1000000.0 + 0.5);


    if (phase_deg >= 0.0) {
        result->phase_mdeg =
            (s32)(phase_deg * 1000.0 + 0.5);
    }
    else {
        result->phase_mdeg =
            (s32)(phase_deg * 1000.0 - 0.5);
    }
}


// ============================================================
// Print Calibrated Result
// ============================================================

void print_calibrated(
    const calibrated_sample_t *result
)
{
    u32 adc_whole;
    u32 adc_frac;

    u32 mv_whole;
    u32 mv_frac;

    s32 phase;
    u32 phase_abs;


    // --------------------------------------------------------
    // ADC peak codes
    // --------------------------------------------------------

    adc_whole = result->adc_peak_mcodes / 1000;
    adc_frac  = result->adc_peak_mcodes % 1000;

    xil_printf(
        "ADC peak:      %d.%03d codes\r\n",
        adc_whole,
        adc_frac
    );


    // --------------------------------------------------------
    // Vpeak
    // --------------------------------------------------------

    mv_whole = result->vpeak_uV / 1000;
    mv_frac  = result->vpeak_uV % 1000;

    xil_printf(
        "Vpeak:         %d.%03d mV\r\n",
        mv_whole,
        mv_frac
    );


    // --------------------------------------------------------
    // Vpp
    // --------------------------------------------------------

    mv_whole = result->vpp_uV / 1000;
    mv_frac  = result->vpp_uV % 1000;

    xil_printf(
        "Vpp:           %d.%03d mV\r\n",
        mv_whole,
        mv_frac
    );


    // --------------------------------------------------------
    // Vrms
    // --------------------------------------------------------

    mv_whole = result->vrms_uV / 1000;
    mv_frac  = result->vrms_uV % 1000;

    xil_printf(
        "Vrms:          %d.%03d mV\r\n",
        mv_whole,
        mv_frac
    );


    // --------------------------------------------------------
    // Phase
    // --------------------------------------------------------

    phase = result->phase_mdeg;

    if (phase < 0) {

        phase_abs = (u32)(-phase);

        xil_printf(
            "Phase:        -%d.%03d deg\r\n",
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
    else {

        phase_abs = (u32)phase;

        xil_printf(
            "Phase:         %d.%03d deg\r\n",
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
}


// ============================================================
// DMA Status
// ============================================================

void print_dma_status(void)
{
    xil_printf(
        "S2MM_DMACR : 0x%08x\r\n",
        Xil_In32(XPAR_AXI_DMA_0_BASEADDR + 0x30)
    );

    xil_printf(
        "S2MM_DMASR : 0x%08x\r\n",
        Xil_In32(XPAR_AXI_DMA_0_BASEADDR + 0x34)
    );

    xil_printf(
        "S2MM_LENGTH: 0x%08x\r\n",
        Xil_In32(XPAR_AXI_DMA_0_BASEADDR + 0x58)
    );
}


// ============================================================
// Main
// ============================================================

int main(void)
{
    XAxiDma_Config *CfgPtr;

    int Status;

    u32 timeout;
    u32 actual_length;

    u64 raw_magnitude;
    s64 raw_phase;

    calibrated_sample_t calibrated;


    xil_printf("\r\n");
    xil_printf("========================================\r\n");
    xil_printf("CORDIC calibrated DMA test\r\n");
    xil_printf("========================================\r\n");


    // ========================================================
    // Locate DMA
    // ========================================================

    CfgPtr = XAxiDma_LookupConfig(
        XPAR_XAXIDMA_0_BASEADDR
    );

    if (CfgPtr == NULL) {
        xil_printf("ERROR: DMA config not found.\r\n");
        return XST_FAILURE;
    }


    // ========================================================
    // Initialize DMA
    // ========================================================

    Status = XAxiDma_CfgInitialize(
        &AxiDma,
        CfgPtr
    );

    if (Status != XST_SUCCESS) {

        xil_printf(
            "ERROR: DMA initialization failed: %d\r\n",
            Status
        );

        print_dma_status();

        return XST_FAILURE;
    }

    xil_printf("DMA initialized successfully.\r\n");


    // ========================================================
    // Close Stream Gate
    // ========================================================

    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR,
        0
    );

    xil_printf("AXIS gate closed.\r\n");


    // ========================================================
    // Initialize Receive Buffer
    // ========================================================

    for (int i = 0; i < RX_LENGTH; i++) {
        RxBuffer[i] = 0xAA;
    }

    Xil_DCacheFlushRange(
        (INTPTR)RxBuffer,
        RX_LENGTH
    );


    // ========================================================
    // Arm DMA
    // ========================================================

    Status = XAxiDma_SimpleTransfer(
        &AxiDma,
        (UINTPTR)RxBuffer,
        RX_LENGTH,
        XAXIDMA_DEVICE_TO_DMA
    );

    if (Status != XST_SUCCESS) {

        xil_printf("ERROR: S2MM failed to arm.\r\n");

        print_dma_status();

        return XST_FAILURE;
    }

    xil_printf("S2MM transfer armed.\r\n");


    // ========================================================
    // Open Stream
    // ========================================================

    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR,
        1
    );

    xil_printf("AXIS gate opened.\r\n");


    // ========================================================
    // Wait for DMA Completion
    // ========================================================

    timeout = DMA_TIMEOUT;

    while (
        XAxiDma_Busy(
            &AxiDma,
            XAXIDMA_DEVICE_TO_DMA
        )
        &&
        timeout > 0
    ) {
        timeout--;
    }


    if (timeout == 0) {

        xil_printf("\r\nERROR: DMA timeout.\r\n");

        print_dma_status();

        Xil_Out32(
            XPAR_STREAM_ENABLE_BASEADDR,
            0
        );

        while (1) {
        }
    }


    // ========================================================
    // Close Gate
    // ========================================================

    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR,
        0
    );


    // ========================================================
    // Check Length
    // ========================================================

    actual_length = Xil_In32(
        XPAR_AXI_DMA_0_BASEADDR + 0x58
    );

    xil_printf(
        "DMA transfer complete: %d bytes\r\n",
        actual_length
    );


    // ========================================================
    // Read DMA Buffer
    // ========================================================

    Xil_DCacheInvalidateRange(
        (INTPTR)RxBuffer,
        RX_LENGTH
    );


    // ========================================================
    // Decode First Five Samples
    // ========================================================

    xil_printf("\r\n");

    for (int start = 0; start < 60; start += 12) {

        xil_printf(
            "----------------------------------------\r\n"
        );

        xil_printf(
            "Sample @ RxBuffer[%d]\r\n",
            start
        );


        unpack(
            &RxBuffer[start],
            &raw_magnitude,
            &raw_phase
        );


        xil_printf(
            "Magnitude raw: 0x%08x%08x\r\n",
            (u32)(raw_magnitude >> 32),
            (u32)(raw_magnitude & 0xFFFFFFFF)
        );

        xil_printf(
            "Phase raw:     0x%08x%08x\r\n",
            (u32)(((u64)raw_phase) >> 32),
            (u32)((u64)raw_phase & 0xFFFFFFFF)
        );


        calibrate(
            raw_magnitude,
            raw_phase,
            &calibrated
        );


        print_calibrated(
            &calibrated
        );
    }


    xil_printf(
        "----------------------------------------\r\n"
    );


    // ========================================================
    // Hold
    // ========================================================

    while (1) {
    }

    return XST_SUCCESS;
}