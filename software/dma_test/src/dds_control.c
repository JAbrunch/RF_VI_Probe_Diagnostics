#include "dds_control.h"
#include "app_config.h"
#include "xparameters.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xstatus.h"

u32 dds_frequency_to_pinc(u32 frequency_hz)
{
    u64 numerator;
    u32 pinc;

    numerator =
        ((u64)frequency_hz << DDS_PHASE_WIDTH) +
        (DDS_CLOCK_HZ / 2U);

    pinc =
        (u32)(numerator / DDS_CLOCK_HZ);

    pinc &= 0x0FFFFFFFU;

    return pinc;
}

int dds_set_frequency(u32 frequency_hz)
{
    u32 pinc;
    u32 readback;

    pinc = dds_frequency_to_pinc(frequency_hz);

    xil_printf("\r\n");
    xil_printf("========================================\r\n");
    xil_printf("DDS programmable PINC test\r\n");
    xil_printf("========================================\r\n");
    xil_printf("Requested DDS frequency: %d Hz\r\n", frequency_hz);
    xil_printf("Calculated PINC:        0x%08x\r\n", pinc);

    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR + DDS_PINC_OFFSET,
        pinc
    );

    readback =
        Xil_In32(
            XPAR_STREAM_ENABLE_BASEADDR + DDS_PINC_OFFSET
        );

    xil_printf("GPIO2 readback:         0x%08x\r\n", readback);

    if (readback != pinc)
    {
        xil_printf("ERROR: GPIO2 PINC readback mismatch.\r\n");
        xil_printf("========================================\r\n");
        return XST_FAILURE;
    }

    xil_printf("GPIO2 PINC write verified.\r\n");
    xil_printf("========================================\r\n");

    return XST_SUCCESS;
}

void stream_gate_set(u32 enable)
{
    Xil_Out32(
        XPAR_STREAM_ENABLE_BASEADDR + STREAM_GATE_OFFSET,
        enable
    );
}
