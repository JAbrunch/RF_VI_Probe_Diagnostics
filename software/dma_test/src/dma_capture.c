#include "dma_capture.h"
#include "app_config.h"
#include "dds_control.h"
#include "xaxidma.h"
#include "xaxidma_hw.h"
#include "xparameters.h"
#include "xil_cache.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xstatus.h"

static XAxiDma AxiDma;

static u8 RxBuffer[RX_LENGTH]
    __attribute__((aligned(64)));

static void print_dma_status(void)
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

int dma_capture_init(void)
{
    XAxiDma_Config *CfgPtr;
    int Status;

    CfgPtr =
        XAxiDma_LookupConfig(
            XPAR_XAXIDMA_0_BASEADDR
        );

    if (CfgPtr == NULL)
    {
        xil_printf("ERROR: DMA config not found.\r\n");
        return XST_FAILURE;
    }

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

    return XST_SUCCESS;
}

int dma_capture_packet(void)
{
    int Status;
    u32 timeout;
    u32 actual_length;

    stream_gate_set(0);

    for (u32 i = 0; i < RX_LENGTH; i++)
    {
        RxBuffer[i] = 0xAA;
    }

    Xil_DCacheFlushRange(
        (INTPTR)RxBuffer,
        RX_LENGTH
    );

    Status =
        XAxiDma_SimpleTransfer(
            &AxiDma,
            (UINTPTR)RxBuffer,
            RX_LENGTH,
            XAXIDMA_DEVICE_TO_DMA
        );

    if (Status != XST_SUCCESS)
    {
        xil_printf("ERROR: S2MM failed to arm.\r\n");
        print_dma_status();
        return XST_FAILURE;
    }

    xil_printf("S2MM transfer armed.\r\n");

    stream_gate_set(1);
    xil_printf("AXIS gate opened.\r\n");

    timeout = DMA_TIMEOUT;

    while (
        XAxiDma_Busy(
            &AxiDma,
            XAXIDMA_DEVICE_TO_DMA
        ) &&
        timeout > 0
    )
    {
        timeout--;
    }

    stream_gate_set(0);

    if (timeout == 0)
    {
        xil_printf("ERROR: DMA timeout.\r\n");
        print_dma_status();
        return XST_FAILURE;
    }

    actual_length =
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR + 0x58
        );

    xil_printf(
        "DMA transfer complete: %d bytes\r\n",
        actual_length
    );

    Xil_DCacheInvalidateRange(
        (INTPTR)RxBuffer,
        RX_LENGTH
    );

    return XST_SUCCESS;
}

const u8 *dma_capture_buffer(void)
{
    return RxBuffer;
}
