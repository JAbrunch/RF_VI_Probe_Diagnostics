#include "zmod_calibration.h"
#include "app_config.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xstatus.h"
#include "xiicps.h"

static XIicPs Iic;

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

static int init_i2c1(void)
{
    XIicPs_Config *IicCfg;
    UINTPTR base_addr;
    int Status;

    base_addr = get_i2c1_baseaddr();

#ifdef SDT
    IicCfg = XIicPs_LookupConfig(base_addr);
#else
#if defined(XPAR_XIICPS_1_DEVICE_ID)
    IicCfg = XIicPs_LookupConfig(XPAR_XIICPS_1_DEVICE_ID);
#elif defined(XPAR_XIICPS_0_DEVICE_ID)
    IicCfg = XIicPs_LookupConfig(XPAR_XIICPS_0_DEVICE_ID);
#else
    IicCfg = NULL;
#endif
#endif

    if (IicCfg == NULL)
    {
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
        return XST_FAILURE;
    }

    return XIicPs_SetSClk(&Iic, IIC_SCLK_RATE);
}

static int zmod_i2c_read(
    u8 slave_addr,
    u16 mem_addr,
    u8 *buffer,
    int length
)
{
    int Status;
    u8 address_bytes[2];

    address_bytes[0] = (u8)((mem_addr >> 8) & 0xFF);
    address_bytes[1] = (u8)(mem_addr & 0xFF);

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

static float bytes_to_float32(const u8 *b)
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

static void print_float6(const char *name, float value)
{
    s32 scaled;
    u32 abs_scaled;

    if (value >= 0.0f)
    {
        scaled = (s32)(value * 1000000.0f + 0.5f);
    }
    else
    {
        scaled = (s32)(value * 1000000.0f - 0.5f);
    }

    if (scaled < 0)
    {
        abs_scaled = (u32)(-scaled);
        xil_printf(
            "%s: -%d.%06d\r\n",
            name,
            abs_scaled / 1000000,
            abs_scaled % 1000000
        );
    }
    else
    {
        abs_scaled = (u32)scaled;
        xil_printf(
            "%s:  %d.%06d\r\n",
            name,
            abs_scaled / 1000000,
            abs_scaled % 1000000
        );
    }
}

int zmod_read_factory_calibration(zmod_factory_cal_t *cal)
{
    int Status;
    u8 magic = 0;
    u8 freq = 0;
    u8 calib[16];

    cal->valid = 0;
    cal->zmod_addr = 0;

    Status = init_i2c1();
    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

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
        cal->zmod_addr = ZMOD_I2C_ADDR_A;
    }
    else
    {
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
            cal->zmod_addr = ZMOD_I2C_ADDR_B;
        }
        else
        {
            return XST_FAILURE;
        }
    }

    Status =
        zmod_i2c_read(
            cal->zmod_addr,
            ZMOD_FREQ_100MHZ_ADDR,
            &freq,
            1
        );

    if (Status != XST_SUCCESS || freq != 100)
    {
        return XST_FAILURE;
    }

    Status =
        zmod_i2c_read(
            cal->zmod_addr,
            ZMOD_CH1_GAIN_100_ADDR,
            calib,
            sizeof(calib)
        );

    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    cal->ch1_cg = bytes_to_float32(&calib[0]);
    cal->ch1_ca = bytes_to_float32(&calib[4]);
    cal->ch2_cg = bytes_to_float32(&calib[8]);
    cal->ch2_ca = bytes_to_float32(&calib[12]);
    cal->valid = 1;

    xil_printf("\r\nFactory calibration @ 100 MHz:\r\n");
    print_float6("CH1 CG", cal->ch1_cg);
    print_float6("CH1 CA", cal->ch1_ca);
    print_float6("CH2 CG", cal->ch2_cg);
    print_float6("CH2 CA", cal->ch2_ca);

    return XST_SUCCESS;
}
