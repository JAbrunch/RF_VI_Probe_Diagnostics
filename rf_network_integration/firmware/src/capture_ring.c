#include "capture_ring.h"
#include "interrupts.h"
#include "xaxidma.h"
#include "xaxidma_hw.h"
#include "xparameters.h"
#include "xil_cache.h"
#include "xil_exception.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xiltimer.h"
#include "xstatus.h"

// SPSC ring: ISR produces, foreground consumes. Slots remain owned until
// all bytes have been copied into lwIP. Full ring stops acquisition explicitly.
static XAxiDma dma;
static u8 buffers[CAPTURE_SLOTS][RX_LENGTH] __attribute__((aligned(64)));
static volatile u32 produced, consumed, running, stop_requested, fault;
static XTime arm_started;
static XTime stop_started;
/*-----------------------------------------------*/

// Critical sections preserve the caller's previous interrupt state
static u32 lock_irq(void) {
    u32 cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    Xil_ExceptionDisableMask(XIL_EXCEPTION_IRQ);
    __asm__ volatile("dmb sy" ::: "memory");
    return cpsr;
}

static void unlock_irq(u32 cpsr) {
    __asm__ volatile("dmb sy" ::: "memory");
    if (!(cpsr & 0x80U)) {
        Xil_ExceptionEnableMask(XIL_EXCEPTION_IRQ);
    }
}
/*-----------------------------------------------*/

// DMA producer: arm a free slot and publish completed blocks from the ISR
static int arm_slot(void) {
    u8 *p = buffers[produced % CAPTURE_SLOTS];

    Xil_DCacheFlushRange((INTPTR)p, RX_LENGTH);
    XTime_GetTime(&arm_started);

    return XAxiDma_SimpleTransfer(
        &dma,
        (UINTPTR)p,
        RX_LENGTH,
        XAXIDMA_DEVICE_TO_DMA
    );
}

static void capture_irq(void *arg) {
    XAxiDma *d = (XAxiDma *)arg;
    u32 irq = XAxiDma_IntrGetIrq(d, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_IntrAckIrq(d, irq, XAXIDMA_DEVICE_TO_DMA);
    if (irq & XAXIDMA_IRQ_ERROR_MASK) {
        fault = 2;
        running = 0;
        return;
    }
    if (!(irq & XAXIDMA_IRQ_IOC_MASK)) {
        return;
    }
    __asm__ volatile("dmb sy" ::: "memory");
    produced++;
    if (stop_requested) {
        running = 0;
        return;
    }
    if ((u32)(produced - consumed) >= CAPTURE_SLOTS) {
        fault = 1;
        running = 0;
        return;
    }
    if (arm_slot() != XST_SUCCESS) {
        fault = 2;
        running = 0;
    }
}
/*-----------------------------------------------*/

// Capture setup and start/stop control
int capture_init(void) {
    XAxiDma_Config *cfg = XAxiDma_LookupConfig(XPAR_XAXIDMA_0_BASEADDR);
    if (cfg == NULL) {
        xil_printf("DMA: lookup failed for base 0x%08x\r\n",
                   (unsigned int)XPAR_XAXIDMA_0_BASEADDR);
        return XST_FAILURE;
    }

    int status = XAxiDma_CfgInitialize(&dma, cfg);
    if (status != XST_SUCCESS) {
        xil_printf("DMA: CfgInitialize failed, status=%d\r\n", status);
        return XST_FAILURE;
    }

    if (XAxiDma_HasSg(&dma)) {
        xil_printf("DMA: scatter/gather enabled; capture requires simple mode\r\n");
        return XST_FAILURE;
    }

    XAxiDma_IntrDisable(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_IntrAckIrq(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DEVICE_TO_DMA);

    status = interrupts_connect(&dma, (void *)capture_irq,
                                cfg->IntrId[0], cfg->IntrParent);
    xil_printf("DMA: interrupts_connect returned %d, IntrId[0]=0x%x\r\n",
               status, (unsigned int)cfg->IntrId[0]);
    return status;
}

int capture_start(void) {
    int status;
    u32 key = lock_irq();
    if (running || produced != consumed || fault) {
        unlock_irq(key);
        return XST_FAILURE;
    }
    produced = consumed = 0;
    stop_requested = 0;
    XAxiDma_IntrAckIrq(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_IntrEnable(&dma, (XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK),
                       XAXIDMA_DEVICE_TO_DMA);
    running = 1;
    status = arm_slot();
    if (status != XST_SUCCESS) {
        running = 0;
        fault = 2;
    }
    unlock_irq(key);
    return status;
}

void capture_request_stop(void) {
    u32 key = lock_irq();

    if (running && !stop_requested) {
        XTime_GetTime(&stop_started);
        stop_requested = 1;
    }

    unlock_irq(key);
}

void capture_service(void) {
    XTime now;
    u32 key;
    u32 timed_out = 0;

    key = lock_irq();

    if (!running) {
        unlock_irq(key);
        return;
    }

    XTime_GetTime(&now);

    u64 stall_limit =
        ((u64)COUNTS_PER_SECOND * DMA_STALL_TIMEOUT_MS) / 1000U;

    u64 stop_limit =
        ((u64)COUNTS_PER_SECOND * DMA_STOP_TIMEOUT_MS) / 1000U;

    if ((now - arm_started >= stall_limit) ||
        (stop_requested && now - stop_started >= stop_limit)) {

        running = 0;
        fault = 3; // DMA timeout
        timed_out = 1;

        XAxiDma_IntrDisable(
            &dma,
            XAXIDMA_IRQ_ALL_MASK,
            XAXIDMA_DEVICE_TO_DMA
        );
    }

    unlock_irq(key);

    if (timed_out) {
        xil_printf("DMA: timeout detected\r\n");
        xil_printf("DMA: S2MM_DMACR = 0x%08x\r\n",
                   Xil_In32(XPAR_XAXIDMA_0_BASEADDR + 0x30U));
        xil_printf("DMA: S2MM_DMASR = 0x%08x\r\n",
                   Xil_In32(XPAR_XAXIDMA_0_BASEADDR + 0x34U));
        xil_printf("DMA: S2MM_LENGTH = 0x%08x\r\n",
                   Xil_In32(XPAR_XAXIDMA_0_BASEADDR + 0x58U));
    }
}

int capture_running(void) {
    return (int)running;
}

u32 capture_fault(void) {
    return fault;
}

u32 capture_completed(void) {
    return produced;
}

u32 capture_queued(void) {
    return produced - consumed;
}
/*-----------------------------------------------*/

// Foreground consumer: inspect, transmit, then release a completed block
int capture_peek(capture_block_t *out) {
    u32 key = lock_irq();
    if (produced == consumed) {
        unlock_irq(key);
        return 0;
    }
    out->data = buffers[consumed % CAPTURE_SLOTS];
    out->sequence = consumed;
    out->first_record = (u64)consumed * (RX_LENGTH / RECORD_BYTES);
    unlock_irq(key);
    Xil_DCacheInvalidateRange((INTPTR)out->data, RX_LENGTH);
    return 1;
}

void capture_release(void) {
    u32 key = lock_irq();
    if (consumed != produced) {
        consumed++;
    }
    unlock_irq(key);
}

void capture_discard(void) {
    u32 key = lock_irq();
    if (!running) {
        consumed = produced;
    }
    unlock_irq(key);
}
