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

static u8 RxBufferA[RX_LENGTH]
    __attribute__((aligned(64)));

static u8 RxBufferB[RX_LENGTH]
    __attribute__((aligned(64)));

static u8 *active_dma_buffer;

static u8 *latest_completed_buffer;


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

    active_dma_buffer = RxBufferA;
    latest_completed_buffer = NULL;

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

int dma_capture_start(void)
{
    int Status;

    Xil_DCacheFlushRange(
        (INTPTR)active_dma_buffer,
        RX_LENGTH
    );

    Status =
        XAxiDma_SimpleTransfer(
            &AxiDma,
            (UINTPTR)active_dma_buffer,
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

    return XST_SUCCESS;

}

int dma_capture_service(void)
{

    int Status;
    u32 timeout;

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

    if (timeout == 0)
    {
        xil_printf("ERROR: DMA timeout.\r\n");
        print_dma_status();
        return XST_FAILURE;
    }

    Xil_DCacheInvalidateRange(
        (INTPTR)active_dma_buffer,
        RX_LENGTH
    );

    latest_completed_buffer = active_dma_buffer;

    if (active_dma_buffer == RxBufferA){
        active_dma_buffer = RxBufferB;
    } else active_dma_buffer = RxBufferA;

    Xil_DCacheFlushRange(
        (INTPTR)active_dma_buffer,
        RX_LENGTH
    );

    Status =
        XAxiDma_SimpleTransfer(
            &AxiDma,
            (UINTPTR)active_dma_buffer,
            RX_LENGTH,
            XAXIDMA_DEVICE_TO_DMA
        );

    if (Status != XST_SUCCESS)
    {
        xil_printf("ERROR: S2MM failed to arm.\r\n");
        print_dma_status();
        return XST_FAILURE;
    }

    return XST_SUCCESS;

}


const u8 *dma_capture_buffer(void)
{
    return latest_completed_buffer;
}
