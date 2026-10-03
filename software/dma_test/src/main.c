#include "xaxidma.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xstatus.h"
#include "xaxidma_hw.h"
#include "xil_cache.h"
#include "xil_io.h"
#include "xiicps.h"


// ============================================================
// Configuration
// ============================================================

// 4096 samples × 12 bytes/sample
#define RX_LENGTH       49152
#define DMA_TIMEOUT     100000000U


// ============================================================
// Verified DSP Calibration Constants
// ============================================================
//
// Raw ADC code
//   -> mixer
//   -> FIR1
//   -> FIR2
//   -> FIR3
//   -> CORDIC
//
// Existing verified digital relationship:
//
// Mraw ≈
//     4
//     × (2046 / 2)
//     × 580472
//     × FIR2_GAIN
//     × FIR3_GAIN
//     × ADC_peak_codes
//
// ============================================================

#define FIR2_GAIN               0.9999523162841797
#define FIR3_GAIN               0.4999713897705078

#define MAG_PER_ADC_PEAK_CODE   2375291424.0


// ============================================================
// Zmod Physical Scaling
// ============================================================
//
// Factory equation:
//
// Vin =
//     Nraw * Range * (1 + CG) / 8192
//     + CA
//
// For AC sinusoidal magnitude:
//
// Avolts =
//     Araw_codes * Range * (1 + CG) / 8192
//
// CA is a DC offset and does NOT affect recovered AC magnitude
// after the DDC / low-pass chain.
//
// ============================================================

#define ZMOD_THEORETICAL_RANGE     1.086
#define ADC_IDEAL_CODES_PER_VOLT   8192.0


// ============================================================
// CORDIC Phase
// ============================================================
//
// degrees = raw_phase / 2^45 × 180
//
// ============================================================

#define PHASE_SCALE             35184372088832.0


// ============================================================
// Zmod Factory Calibration I2C Addresses
// ============================================================

#define ZMOD_I2C_ADDR_A             0x30
#define ZMOD_I2C_ADDR_B             0x31

#define ZMOD_FACTORY_MAGIC_ADDR     0x8100
#define ZMOD_FACTORY_MAGIC_VALUE    0xDD

// Frequency[3] = 100 MHz
#define ZMOD_FREQ_100MHZ_ADDR       0x8108

// Factory coefficients for F[3] = 100 MHz
#define ZMOD_CH1_GAIN_100_ADDR      0x813F
#define ZMOD_CH1_OFFSET_100_ADDR    0x8143
#define ZMOD_CH2_GAIN_100_ADDR      0x8147
#define ZMOD_CH2_OFFSET_100_ADDR    0x814B

#define IIC_SCLK_RATE               100000U

// Zynq-7000 PS I2C1 physical base address
#define ZYNQ_PS_I2C1_BASEADDR       0xE0005000U


// ============================================================
// Globals
// ============================================================

XAxiDma AxiDma;

XIicPs Iic;

u8 RxBuffer[RX_LENGTH] __attribute__((aligned(64)));


// ============================================================
// Factory Calibration Structure
// ============================================================

typedef struct
{
    float ch1_cg;
    float ch1_ca;

    float ch2_cg;
    float ch2_ca;

    u8 zmod_addr;

    int valid;

} zmod_factory_cal_t;


zmod_factory_cal_t ZmodCal;


// ============================================================
// Calibrated DSP Result
// ============================================================

typedef struct
{
    // Recovered RAW ADC amplitude
    u32 adc_peak_raw_mcodes;

    // Equivalent amplitude after Zmod factory gain correction
    u32 adc_peak_cal_mcodes;

    // Physical voltage
    u32 vpeak_uV;
    u32 vpp_uV;
    u32 vrms_uV;

    // Phase in milli-degrees
    s32 phase_mdeg;

} calibrated_sample_t;


// ============================================================
// Locate PS I2C1
// ============================================================

static UINTPTR get_i2c1_baseaddr(void)
{
#if defined(XPAR_XIICPS_0_BASEADDR)

    return (UINTPTR)XPAR_XIICPS_0_BASEADDR;

#elif defined(XPAR_XIICPS_1_BASEADDR)

    return (UINTPTR)XPAR_XIICPS_1_BASEADDR;

#elif defined(XPAR_PS7_I2C_1_BASEADDR)

    return (UINTPTR)XPAR_PS7_I2C_1_BASEADDR;

#else

    return (UINTPTR)ZYNQ_PS_I2C1_BASEADDR;

#endif
}


// ============================================================
// Initialize PS I2C1
// ============================================================

static int init_i2c1(void)
{
    XIicPs_Config *IicCfg;

    UINTPTR base_addr;

    int Status;


    base_addr =
        get_i2c1_baseaddr();


    xil_printf(
        "Looking for PS I2C1 at 0x%08x\r\n",
        (u32)base_addr
    );


#ifdef SDT

    IicCfg =
        XIicPs_LookupConfig(
            base_addr
        );

#else

#if defined(XPAR_XIICPS_1_DEVICE_ID)

    IicCfg =
        XIicPs_LookupConfig(
            XPAR_XIICPS_1_DEVICE_ID
        );

#elif defined(XPAR_XIICPS_0_DEVICE_ID)

    IicCfg =
        XIicPs_LookupConfig(
            XPAR_XIICPS_0_DEVICE_ID
        );

#else

    IicCfg = NULL;

#endif

#endif


    if (IicCfg == NULL)
    {
        xil_printf(
            "ERROR: I2C1 configuration not found.\r\n"
        );

        return XST_FAILURE;
    }


    Status =
        XIicPs_CfgInitialize(
            &Iic,
            IicCfg,
            IicCfg->BaseAddress
        );


    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "ERROR: I2C initialization failed: %d\r\n",
            Status
        );

        return XST_FAILURE;
    }


    Status =
        XIicPs_SetSClk(
            &Iic,
            IIC_SCLK_RATE
        );


    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "ERROR: Failed setting I2C clock: %d\r\n",
            Status
        );

        return XST_FAILURE;
    }


    xil_printf(
        "PS I2C1 initialized at 100 kHz.\r\n"
    );


    return XST_SUCCESS;
}


// ============================================================
// Read Zmod MCU Memory Over I2C
// ============================================================
//
// The ATtiny acts like an I2C memory device.
//
// First:
//      send 16-bit memory address
//
// Then:
//      read requested data bytes
//
// ============================================================

static int zmod_i2c_read(
    u8 slave_addr,
    u16 mem_addr,
    u8 *buffer,
    int length
)
{
    int Status;

    u8 address_bytes[2];


    address_bytes[0] =
        (u8)((mem_addr >> 8) & 0xFF);

    address_bytes[1] =
        (u8)(mem_addr & 0xFF);


    // --------------------------------------------------------
    // Set Memory Address
    // --------------------------------------------------------

    Status =
        XIicPs_MasterSendPolled(
            &Iic,
            address_bytes,
            2,
            slave_addr
        );


    if (Status != XST_SUCCESS)
    {
        return Status;
    }


    while (XIicPs_BusIsBusy(&Iic))
    {
    }


    // --------------------------------------------------------
    // Read Data
    // --------------------------------------------------------

    Status =
        XIicPs_MasterRecvPolled(
            &Iic,
            buffer,
            length,
            slave_addr
        );


    if (Status != XST_SUCCESS)
    {
        return Status;
    }


    while (XIicPs_BusIsBusy(&Iic))
    {
    }


    return XST_SUCCESS;
}


// ============================================================
// Convert Little-Endian Bytes to IEEE-754 Float32
// ============================================================

static float bytes_to_float32(
    const u8 *b
)
{
    union
    {
        u32 bits;

        float value;

    } convert;


    convert.bits =

          ((u32)b[0])

        | ((u32)b[1] << 8)

        | ((u32)b[2] << 16)

        | ((u32)b[3] << 24);


    return convert.value;
}


// ============================================================
// Print Float Without %f
// ============================================================

static void print_float6(
    const char *name,
    float value
)
{
    s32 scaled;

    u32 abs_scaled;


    if (value >= 0.0f)
    {
        scaled =
            (s32)(
                value *
                1000000.0f +
                0.5f
            );
    }
    else
    {
        scaled =
            (s32)(
                value *
                1000000.0f -
                0.5f
            );
    }


    if (scaled < 0)
    {
        abs_scaled =
            (u32)(-scaled);


        xil_printf(
            "%s: -%d.%06d\r\n",
            name,
            abs_scaled / 1000000,
            abs_scaled % 1000000
        );
    }
    else
    {
        abs_scaled =
            (u32)scaled;


        xil_printf(
            "%s:  %d.%06d\r\n",
            name,
            abs_scaled / 1000000,
            abs_scaled % 1000000
        );
    }
}


// ============================================================
// Read Zmod Factory Calibration
// ============================================================

static int read_zmod_factory_calibration(void)
{
    int Status;

    u8 magic = 0;

    u8 freq = 0;

    u8 calib[16];


    ZmodCal.valid = 0;

    ZmodCal.zmod_addr = 0;


    xil_printf("\r\n");

    xil_printf(
        "========================================\r\n"
    );

    xil_printf(
        "Zmod factory calibration read\r\n"
    );

    xil_printf(
        "========================================\r\n"
    );


    // ========================================================
    // Initialize I2C
    // ========================================================

    Status =
        init_i2c1();


    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }


    // ========================================================
    // Probe Port A
    // ========================================================

    Status =
        zmod_i2c_read(
            ZMOD_I2C_ADDR_A,
            ZMOD_FACTORY_MAGIC_ADDR,
            &magic,
            1
        );


    if (
        Status == XST_SUCCESS &&
        magic == ZMOD_FACTORY_MAGIC_VALUE
    )
    {
        ZmodCal.zmod_addr =
            ZMOD_I2C_ADDR_A;


        xil_printf(
            "Zmod detected at 0x30 (Port A).\r\n"
        );
    }
    else
    {
        // ====================================================
        // Probe Port B
        // ====================================================

        magic = 0;


        Status =
            zmod_i2c_read(
                ZMOD_I2C_ADDR_B,
                ZMOD_FACTORY_MAGIC_ADDR,
                &magic,
                1
            );


        if (
            Status == XST_SUCCESS &&
            magic == ZMOD_FACTORY_MAGIC_VALUE
        )
        {
            ZmodCal.zmod_addr =
                ZMOD_I2C_ADDR_B;


            xil_printf(
                "Zmod detected at 0x31 (Port B).\r\n"
            );
        }
        else
        {
            xil_printf(
                "ERROR: No valid Zmod factory "
                "memory found.\r\n"
            );

            return XST_FAILURE;
        }
    }


    xil_printf(
        "Factory magic @ 0x8100: 0x%02x\r\n",
        magic
    );


    // ========================================================
    // Verify 100 MHz Entry
    // ========================================================

    Status =
        zmod_i2c_read(
            ZmodCal.zmod_addr,
            ZMOD_FREQ_100MHZ_ADDR,
            &freq,
            1
        );


    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "ERROR: Failed reading Frequency[3].\r\n"
        );

        return XST_FAILURE;
    }


    xil_printf(
        "Frequency[3]: %d MHz\r\n",
        freq
    );


    if (freq != 100)
    {
        xil_printf(
            "ERROR: Expected calibration set "
            "F[3] = 100 MHz.\r\n"
        );

        return XST_FAILURE;
    }


    // ========================================================
    // Read All Four Factory Coefficients
    //
    // 0x813F CH1 CG
    // 0x8143 CH1 CA
    // 0x8147 CH2 CG
    // 0x814B CH2 CA
    // ========================================================

    Status =
        zmod_i2c_read(
            ZmodCal.zmod_addr,
            ZMOD_CH1_GAIN_100_ADDR,
            calib,
            sizeof(calib)
        );


    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "ERROR: Failed reading factory coefficients.\r\n"
        );

        return XST_FAILURE;
    }


    // ========================================================
    // Decode Float32 Coefficients
    // ========================================================

    ZmodCal.ch1_cg =
        bytes_to_float32(
            &calib[0]
        );


    ZmodCal.ch1_ca =
        bytes_to_float32(
            &calib[4]
        );


    ZmodCal.ch2_cg =
        bytes_to_float32(
            &calib[8]
        );


    ZmodCal.ch2_ca =
        bytes_to_float32(
            &calib[12]
        );


    ZmodCal.valid = 1;


    // ========================================================
    // Print Results
    // ========================================================

    xil_printf("\r\n");

    xil_printf(
        "Factory calibration @ 100 MHz:\r\n"
    );


    print_float6(
        "CH1 CG",
        ZmodCal.ch1_cg
    );


    print_float6(
        "CH1 CA",
        ZmodCal.ch1_ca
    );


    print_float6(
        "CH2 CG",
        ZmodCal.ch2_cg
    );


    print_float6(
        "CH2 CA",
        ZmodCal.ch2_ca
    );


    xil_printf(
        "========================================\r\n"
    );


    return XST_SUCCESS;
}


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

        | ((u64)sample[1] << 8)

        | ((u64)sample[2] << 16)

        | ((u64)sample[3] << 24)

        | ((u64)sample[4] << 32)

        | ((u64)sample[5] << 40);


    phase_temp =

          (u64)sample[6]

        | ((u64)sample[7] << 8)

        | ((u64)sample[8] << 16)

        | ((u64)sample[9] << 24)

        | ((u64)sample[10] << 32)

        | ((u64)sample[11] << 40);


    // Sign-extend signed 48-bit phase
    if (phase_temp & (1ULL << 47))
    {
        phase_temp |=
            0xFFFF000000000000ULL;
    }


    *raw_phase =
        (s64)phase_temp;
}


// ============================================================
// Apply DSP + Zmod Factory Calibration
// ============================================================

void calibrate(
    u64 raw_magnitude,
    s64 raw_phase,
    calibrated_sample_t *result
)
{
    double combined_fir_gain;

    double adc_peak_raw;

    double zmod_gain_factor;

    double adc_peak_cal;

    double vpeak;

    double vpp;

    double vrms;

    double phase_deg;


    // --------------------------------------------------------
    // Undo Known Digital DSP Scaling
    // --------------------------------------------------------

    combined_fir_gain =

        FIR2_GAIN *
        FIR3_GAIN;


    adc_peak_raw =

        (double)raw_magnitude /

        (
            MAG_PER_ADC_PEAK_CODE *
            combined_fir_gain
        );


    // --------------------------------------------------------
    // Apply Factory Zmod CH1 Gain Calibration
    //
    // This DMA path currently represents the voltage channel.
    //
    // Factory relationship:
    //
    // calibrated amplitude =
    //     raw amplitude × 1.086 × (1 + CG)
    //
    // CA is a DC offset and therefore does not contribute
    // to the recovered AC tone magnitude.
    // --------------------------------------------------------

    if (ZmodCal.valid)
    {
        zmod_gain_factor =

            ZMOD_THEORETICAL_RANGE *
            (
                1.0 +
                (double)ZmodCal.ch1_cg
            );
    }
    else
    {
        // Fallback: no factory correction
        zmod_gain_factor =
            1.0;
    }


    adc_peak_cal =

        adc_peak_raw *
        zmod_gain_factor;


    // --------------------------------------------------------
    // Convert Factory-Calibrated Equivalent Codes to Volts
    // --------------------------------------------------------

    vpeak =

        adc_peak_cal /
        ADC_IDEAL_CODES_PER_VOLT;


    vpp =

        2.0 *
        vpeak;


    vrms =

        vpeak *
        0.7071067811865475;


    // --------------------------------------------------------
    // Phase
    // --------------------------------------------------------

    phase_deg =

        (
            (double)raw_phase /
            PHASE_SCALE
        ) *
        180.0;


    // --------------------------------------------------------
    // Store Scaled Integer Results
    // --------------------------------------------------------

    result->adc_peak_raw_mcodes =

        (u32)(
            adc_peak_raw *
            1000.0 +
            0.5
        );


    result->adc_peak_cal_mcodes =

        (u32)(
            adc_peak_cal *
            1000.0 +
            0.5
        );


    result->vpeak_uV =

        (u32)(
            vpeak *
            1000000.0 +
            0.5
        );


    result->vpp_uV =

        (u32)(
            vpp *
            1000000.0 +
            0.5
        );


    result->vrms_uV =

        (u32)(
            vrms *
            1000000.0 +
            0.5
        );


    if (phase_deg >= 0.0)
    {
        result->phase_mdeg =

            (s32)(
                phase_deg *
                1000.0 +
                0.5
            );
    }
    else
    {
        result->phase_mdeg =

            (s32)(
                phase_deg *
                1000.0 -
                0.5
            );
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
    // Raw ADC Peak
    // --------------------------------------------------------

    adc_whole =
        result->adc_peak_raw_mcodes /
        1000;


    adc_frac =
        result->adc_peak_raw_mcodes %
        1000;


    xil_printf(
        "ADC peak raw:  %d.%03d codes\r\n",
        adc_whole,
        adc_frac
    );


    // --------------------------------------------------------
    // Factory-Calibrated Equivalent ADC Peak
    // --------------------------------------------------------

    adc_whole =
        result->adc_peak_cal_mcodes /
        1000;


    adc_frac =
        result->adc_peak_cal_mcodes %
        1000;


    xil_printf(
        "ADC peak cal:  %d.%03d codes\r\n",
        adc_whole,
        adc_frac
    );


    // --------------------------------------------------------
    // Vpeak
    // --------------------------------------------------------

    mv_whole =
        result->vpeak_uV /
        1000;


    mv_frac =
        result->vpeak_uV %
        1000;


    xil_printf(
        "Vpeak:         %d.%03d mV\r\n",
        mv_whole,
        mv_frac
    );


    // --------------------------------------------------------
    // Vpp
    // --------------------------------------------------------

    mv_whole =
        result->vpp_uV /
        1000;


    mv_frac =
        result->vpp_uV %
        1000;


    xil_printf(
        "Vpp:           %d.%03d mV\r\n",
        mv_whole,
        mv_frac
    );


    // --------------------------------------------------------
    // Vrms
    // --------------------------------------------------------

    mv_whole =
        result->vrms_uV /
        1000;


    mv_frac =
        result->vrms_uV %
        1000;


    xil_printf(
        "Vrms:          %d.%03d mV\r\n",
        mv_whole,
        mv_frac
    );


    // --------------------------------------------------------
    // Phase
    // --------------------------------------------------------

    phase =
        result->phase_mdeg;


    if (phase < 0)
    {
        phase_abs =
            (u32)(-phase);


        xil_printf(
            "Phase:        -%d.%03d deg\r\n",
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
    else
    {
        phase_abs =
            (u32)phase;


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
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR +
            0x30
        )
    );


    xil_printf(
        "S2MM_DMASR : 0x%08x\r\n",
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR +
            0x34
        )
    );


    xil_printf(
        "S2MM_LENGTH: 0x%08x\r\n",
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR +
            0x58
        )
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

    xil_printf(
        "========================================\r\n"
    );

    xil_printf(
        "CORDIC calibrated DMA test\r\n"
    );

    xil_printf(
        "========================================\r\n"
    );


    // ========================================================
    // Read Zmod Factory Calibration
    // ========================================================

    Status =
        read_zmod_factory_calibration();


    if (Status != XST_SUCCESS)
    {
        xil_printf("\r\n");

        xil_printf(
            "WARNING: Factory calibration read failed.\r\n"
        );

        xil_printf(
            "Voltage output will use raw ADC scaling.\r\n"
        );

        xil_printf("\r\n");
    }


    // ========================================================
    // Locate DMA
    // ========================================================

    CfgPtr =
        XAxiDma_LookupConfig(
            XPAR_XAXIDMA_0_BASEADDR
        );


    if (CfgPtr == NULL)
    {
        xil_printf(
            "ERROR: DMA config not found.\r\n"
        );

        return XST_FAILURE;
    }


    // ========================================================
    // Initialize DMA
    // ========================================================

    Status =
        XAxiDma_CfgInitialize(
            &AxiDma,
            CfgPtr
        );


    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "ERROR: DMA initialization failed: %d\r\n",
            Status
        );


        print_dma_status();


        return XST_FAILURE;
    }


    xil_printf(
        "DMA initialized successfully.\r\n"
    );


    // ========================================================
    // Close Stream Gate
    // ========================================================

    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR,
        0
    );


    xil_printf(
        "AXIS gate closed.\r\n"
    );


    // ========================================================
    // Initialize Receive Buffer
    // ========================================================

    for (
        int i = 0;
        i < RX_LENGTH;
        i++
    )
    {
        RxBuffer[i] =
            0xAA;
    }


    Xil_DCacheFlushRange(
        (INTPTR)RxBuffer,
        RX_LENGTH
    );


    // ========================================================
    // Arm DMA
    // ========================================================

    Status =
        XAxiDma_SimpleTransfer(
            &AxiDma,
            (UINTPTR)RxBuffer,
            RX_LENGTH,
            XAXIDMA_DEVICE_TO_DMA
        );


    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "ERROR: S2MM failed to arm.\r\n"
        );


        print_dma_status();


        return XST_FAILURE;
    }


    xil_printf(
        "S2MM transfer armed.\r\n"
    );


    xil_printf(
        "DMA armed - STOP HERE\r\n"
    );


    // ========================================================
    // Open Stream
    // ========================================================

    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR,
        1
    );


    xil_printf(
        "AXIS gate opened.\r\n"
    );


    // ========================================================
    // Wait for DMA Completion
    // ========================================================

    timeout =
        DMA_TIMEOUT;


    while (
        XAxiDma_Busy(
            &AxiDma,
            XAXIDMA_DEVICE_TO_DMA
        )
        &&
        timeout > 0
    )
    {
        timeout--;
    }


    if (timeout == 0)
    {
        xil_printf(
            "\r\nERROR: DMA timeout.\r\n"
        );


        print_dma_status();


        Xil_Out32(
            XPAR_STREAM_ENABLE_BASEADDR,
            0
        );


        while (1)
        {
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

    actual_length =
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR +
            0x58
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


    for (
        int start = 0;
        start < 60;
        start += 12
    )
    {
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
            (u32)(
                raw_magnitude >> 32
            ),
            (u32)(
                raw_magnitude &
                0xFFFFFFFFULL
            )
        );


        xil_printf(
            "Phase raw:     0x%08x%08x\r\n",
            (u32)(
                ((u64)raw_phase) >> 32
            ),
            (u32)(
                ((u64)raw_phase) &
                0xFFFFFFFFULL
            )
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

    while (1)
    {
    }


    return XST_SUCCESS;
}