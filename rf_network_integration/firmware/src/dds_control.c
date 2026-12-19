#include "dds_control.h"
#include "app_config.h"
#include "xparameters.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xstatus.h"

u32 dds_frequency_to_pinc(u32 frequency_hz) {
    u64 numerator;
    u32 pinc;

    numerator = ((u64)frequency_hz << DDS_PHASE_WIDTH) + (DDS_CLOCK_HZ / 2U);

    pinc = (u32)(numerator / DDS_CLOCK_HZ);

    pinc &= 0x0FFFFFFFU;

    return pinc;
}

int dds_set_frequency(u32 frequency_hz) {
    u32 pinc = dds_frequency_to_pinc(frequency_hz);

    /* GPIO2 is output-only. Reading GPIO2_DATA returns zero. */
    Xil_Out32(XPAR_STREAM_ENABLE_BASEADDR + DDS_PINC_OFFSET, pinc);

    xil_printf("DDS: requested %u Hz, wrote PINC 0x%08x\r\n",
               frequency_hz, pinc);
    return XST_SUCCESS;
}

void stream_gate_set(u32 enable) {
    Xil_Out32(XPAR_STREAM_ENABLE_BASEADDR + STREAM_GATE_OFFSET, enable);
}
