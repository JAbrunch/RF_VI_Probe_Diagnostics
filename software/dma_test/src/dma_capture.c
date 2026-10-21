#include "dma_capture.h"
#include "app_config.h"
#include "interrupts.h"

#include "xaxidma.h"
#include "xaxidma_hw.h"

#include "xparameters.h"
#include "xil_cache.h"
#include "xil_exception.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xstatus.h"


#define DMA_S2MM_IRQ_MASK \
    (XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK)


static XAxiDma AxiDma;


static u8 RxBufferA[RX_LENGTH]
    __attribute__((aligned(64)));

static u8 RxBufferB[RX_LENGTH]
    __attribute__((aligned(64)));


static u8 * volatile active_dma_buffer;

static u8 * volatile latest_completed_buffer;


static volatile int buffer_ready;
static volatile int dma_error;
static volatile int capture_running;



static void print_dma_status(void)
{
    xil_printf(
        "S2MM_DMACR : 0x%08x\r\n",
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR + 0x30
        )
    );

    xil_printf(
        "S2MM_DMASR : 0x%08x\r\n",
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR + 0x34
        )
    );

    xil_printf(
        "S2MM_LENGTH: 0x%08x\r\n",
        Xil_In32(
            XPAR_AXI_DMA_0_BASEADDR + 0x58
        )
    );
}



static void dma_capture_isr(void *Callback)
{
    XAxiDma *DmaPtr;
    u32 IrqStatus;
    int Status;


    DmaPtr =
        (XAxiDma *)Callback;


    IrqStatus =
        XAxiDma_IntrGetIrq(
            DmaPtr,
            XAXIDMA_DEVICE_TO_DMA
        );


    XAxiDma_IntrAckIrq(
        DmaPtr,
        IrqStatus,
        XAXIDMA_DEVICE_TO_DMA
    );


    if (
        !(IrqStatus & XAXIDMA_IRQ_ALL_MASK)
    )
    {
        return;
    }


    if (
        IrqStatus & XAXIDMA_IRQ_ERROR_MASK
    )
    {
        dma_error = 1;
        capture_running = 0;

        XAxiDma_IntrDisable(
            DmaPtr,
            DMA_S2MM_IRQ_MASK,
            XAXIDMA_DEVICE_TO_DMA
        );

        return;
    }


    if (
        IrqStatus & XAXIDMA_IRQ_IOC_MASK
    )
    {
        latest_completed_buffer =
            active_dma_buffer;

        buffer_ready = 1;


        if (!capture_running)
        {
            return;
        }


        if (
            active_dma_buffer == RxBufferA
        )
        {
            active_dma_buffer =
                RxBufferB;
        }
        else
        {
            active_dma_buffer =
                RxBufferA;
        }


        Xil_DCacheFlushRange(
            (INTPTR)active_dma_buffer,
            RX_LENGTH
        );


        Status =
            XAxiDma_SimpleTransfer(
                DmaPtr,
                (UINTPTR)active_dma_buffer,
                RX_LENGTH,
                XAXIDMA_DEVICE_TO_DMA
            );


        if (
            Status != XST_SUCCESS
        )
        {
            dma_error = 1;
            capture_running = 0;

            XAxiDma_IntrDisable(
                DmaPtr,
                DMA_S2MM_IRQ_MASK,
                XAXIDMA_DEVICE_TO_DMA
            );

            return;
        }
    }
}



int dma_capture_init(void)
{
    XAxiDma_Config *CfgPtr;
    int Status;


    xil_printf(
        "DMA init: entering dma_capture_init()\r\n"
    );


    active_dma_buffer =
        RxBufferA;

    latest_completed_buffer =
        NULL;

    buffer_ready = 0;
    dma_error = 0;
    capture_running = 0;


    /*
     * Step 1: DMA config lookup.
     */
    xil_printf(
        "DMA init: LookupConfig...\r\n"
    );


    CfgPtr =
        XAxiDma_LookupConfig(
            XPAR_XAXIDMA_0_BASEADDR
        );


    if (
        CfgPtr == NULL
    )
    {
        xil_printf(
            "ERROR: DMA config not found.\r\n"
        );

        return XST_FAILURE;
    }


    xil_printf(
        "DMA init: LookupConfig OK\r\n"
    );


    xil_printf(
        "DMA config: IntrId[0]=0x%08x IntrId[1]=0x%08x Parent=0x%08x\r\n",
        (u32)CfgPtr->IntrId[0],
        (u32)CfgPtr->IntrId[1],
        (u32)CfgPtr->IntrParent
    );


    /*
     * Step 2: DMA driver initialization.
     */
    xil_printf(
        "DMA init: CfgInitialize...\r\n"
    );


    Status =
        XAxiDma_CfgInitialize(
            &AxiDma,
            CfgPtr
        );


    xil_printf(
        "DMA init: CfgInitialize returned %d\r\n",
        Status
    );


    if (
        Status != XST_SUCCESS
    )
    {
        xil_printf(
            "ERROR: DMA initialization failed: %d\r\n",
            Status
        );

        print_dma_status();

        return XST_FAILURE;
    }


    /*
     * Step 3: Confirm Simple Mode.
     */
    xil_printf(
        "DMA init: checking SG mode...\r\n"
    );


    if (
        XAxiDma_HasSg(
            &AxiDma
        )
    )
    {
        xil_printf(
            "ERROR: DMA is configured for SG mode.\r\n"
        );

        return XST_FAILURE;
    }


    xil_printf(
        "DMA init: Simple Mode confirmed\r\n"
    );


    /*
     * Step 4: Disable current DMA interrupt sources.
     */
    xil_printf(
        "DMA init: disabling DMA IRQs...\r\n"
    );


    XAxiDma_IntrDisable(
        &AxiDma,
        XAXIDMA_IRQ_ALL_MASK,
        XAXIDMA_DEVICE_TO_DMA
    );


    xil_printf(
        "DMA init: DMA IRQ disable returned\r\n"
    );


    /*
     * Step 5: Clear stale DMA interrupt status.
     */
    xil_printf(
        "DMA init: acknowledging stale IRQs...\r\n"
    );


    XAxiDma_IntrAckIrq(
        &AxiDma,
        XAXIDMA_IRQ_ALL_MASK,
        XAXIDMA_DEVICE_TO_DMA
    );


    xil_printf(
        "DMA init: stale IRQ acknowledge returned\r\n"
    );


    /*
     * Step 6: Connect DMA S2MM interrupt to processor.
     */
    xil_printf(
        "DMA init: connecting interrupt...\r\n"
    );


    xil_printf(
        "DMA init: using IntrId[1]=0x%08x Parent=0x%08x\r\n",
        (u32)CfgPtr->IntrId[0],
        (u32)CfgPtr->IntrParent
    );


    Status =
        interrupts_connect(
            &AxiDma,
            &dma_capture_isr,
            CfgPtr->IntrId[0],
            CfgPtr->IntrParent
        );


    xil_printf(
        "DMA init: interrupts_connect returned %d\r\n",
        Status
    );


    if (
        Status != XST_SUCCESS
    )
    {
        xil_printf(
            "ERROR: DMA interrupt setup failed.\r\n"
        );

        return XST_FAILURE;
    }


    xil_printf(
        "DMA initialized with S2MM interrupt support.\r\n"
    );


    return XST_SUCCESS;
}



int dma_capture_start(void)
{
    int Status;


    latest_completed_buffer =
        NULL;

    buffer_ready = 0;
    dma_error = 0;


    XAxiDma_IntrAckIrq(
        &AxiDma,
        XAXIDMA_IRQ_ALL_MASK,
        XAXIDMA_DEVICE_TO_DMA
    );


    XAxiDma_IntrEnable(
        &AxiDma,
        DMA_S2MM_IRQ_MASK,
        XAXIDMA_DEVICE_TO_DMA
    );


    Xil_DCacheFlushRange(
        (INTPTR)active_dma_buffer,
        RX_LENGTH
    );


    capture_running = 1;


    Status =
        XAxiDma_SimpleTransfer(
            &AxiDma,
            (UINTPTR)active_dma_buffer,
            RX_LENGTH,
            XAXIDMA_DEVICE_TO_DMA
        );


    if (
        Status != XST_SUCCESS
    )
    {
        capture_running = 0;

        XAxiDma_IntrDisable(
            &AxiDma,
            DMA_S2MM_IRQ_MASK,
            XAXIDMA_DEVICE_TO_DMA
        );

        xil_printf(
            "ERROR: S2MM failed to arm.\r\n"
        );

        print_dma_status();

        return XST_FAILURE;
    }


    xil_printf(
        "S2MM interrupt-driven transfer armed.\r\n"
    );


    return XST_SUCCESS;
}



int dma_capture_stop(void)
{
    u32 timeout_dma_capture;
    u32 timeout_dma_reset;


    capture_running = 0;


    if (!dma_error)
    {
        timeout_dma_capture =
            DMA_TIMEOUT;


        while (
            XAxiDma_Busy(
                &AxiDma,
                XAXIDMA_DEVICE_TO_DMA
            ) &&
            timeout_dma_capture > 0
        )
        {
            timeout_dma_capture--;
        }


        if (
            timeout_dma_capture == 0
        )
        {
            xil_printf(
                "ERROR: DMA capture completion timeout.\r\n"
            );

            print_dma_status();

            return XST_FAILURE;
        }
    }


    XAxiDma_IntrDisable(
        &AxiDma,
        XAXIDMA_IRQ_ALL_MASK,
        XAXIDMA_DEVICE_TO_DMA
    );


    XAxiDma_IntrAckIrq(
        &AxiDma,
        XAXIDMA_IRQ_ALL_MASK,
        XAXIDMA_DEVICE_TO_DMA
    );


    timeout_dma_reset =
        DMA_TIMEOUT;


    XAxiDma_Reset(
        &AxiDma
    );


    while (
        !XAxiDma_ResetIsDone(
            &AxiDma
        ) &&
        timeout_dma_reset > 0
    )
    {
        timeout_dma_reset--;
    }


    if (
        timeout_dma_reset == 0
    )
    {
        xil_printf(
            "ERROR: DMA reset timeout.\r\n"
        );

        print_dma_status();

        return XST_FAILURE;
    }


    active_dma_buffer =
        RxBufferA;

    latest_completed_buffer =
        NULL;

    buffer_ready = 0;
    dma_error = 0;


    return XST_SUCCESS;
}



const u8 *dma_capture_take_buffer(void)
{
    const u8 *completed_buffer;


    completed_buffer =
        NULL;


    Xil_ExceptionDisableMask(
        XIL_EXCEPTION_IRQ
    );


    if (buffer_ready)
    {
        completed_buffer =
            latest_completed_buffer;

        buffer_ready = 0;
    }


    Xil_ExceptionEnableMask(
        XIL_EXCEPTION_IRQ
    );


    if (
        completed_buffer != NULL
    )
    {
        Xil_DCacheInvalidateRange(
            (INTPTR)completed_buffer,
            RX_LENGTH
        );
    }


    return completed_buffer;
}



int dma_capture_has_error(void)
{
    return dma_error;
}