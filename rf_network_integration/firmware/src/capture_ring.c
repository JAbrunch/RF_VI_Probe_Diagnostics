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
#include "xinterrupt_wrap.h"
#include "xpseudo_asm.h"
#include "xstatus.h"

// SPSC ring: ISR produces, foreground consumes. Slots remain owned until
// all bytes have been copied into lwIP. Full ring stops acquisition explicitly.
static XAxiDma dma;
static u8 buffers[CAPTURE_SLOTS][RX_LENGTH] __attribute__((aligned(64)));
static volatile u32 produced, consumed, running, stop_requested, fault;
// A run publishes nothing until one transfer has ended exactly on a packet
// boundary. The PL stream is not gated in the active export (axis_gate
// stream_enable is tied to a constant), so the first arm normally lands
// mid-packet and that transfer ends early at the packet's TLAST.
static volatile u32 aligned, resynced, last_short_length;
// S2MM events the main loop found latched before the ISR ran (see capture_service).
static u32 foreground_events;
static u32 framing_reported;
#define FOREGROUND_EVENT_PRINTS 8U
static XTime arm_started;
// Timing of the first DMA completions after Start, printed by capture_service().
#define TRACE_EVENTS 8U
static XTime run_started;
static volatile u32 trace_count;
static u32 trace_printed;
static u32 trace_us[TRACE_EVENTS], trace_len[TRACE_EVENTS];
static XTime stop_started;
static UINTPTR gic_dist;
static u32 gic_id;

#define S2MM_REG(offset) (XPAR_XAXIDMA_0_BASEADDR + XAXIDMA_RX_OFFSET + (offset))

// Elapsed time comes from the Cortex-A9 global timer: a 64-bit up-counter at
// CPU_CLK/2 (= COUNTS_PER_SECOND). Do not use XTime_GetTime() here: with this
// BSP's xiltimer (XSLEEPTIMER_IS_SCUTIMER) it returns the 32-bit SCU private
// timer, which counts DOWN, so (now - then) wraps and the watchdog fired on the
// first loop pass after Start (board run 2026-12-04: fault=3, zero blocks).
#define GTIMER_COUNTER_LO 0xF8F00200U
#define GTIMER_COUNTER_HI 0xF8F00204U
#define GTIMER_CONTROL    0xF8F00208U

static void capture_clock_init(void) {
    u32 control = Xil_In32(GTIMER_CONTROL);
    if (!(control & 1U)) {
        Xil_Out32(GTIMER_CONTROL, control | 1U); // enable, prescaler unchanged (0)
    }
}

static XTime capture_now(void) {
    u32 hi, lo;
    do {
        hi = Xil_In32(GTIMER_COUNTER_HI);
        lo = Xil_In32(GTIMER_COUNTER_LO);
    } while (hi != Xil_In32(GTIMER_COUNTER_HI));
    return ((XTime)hi << 32) | lo;
}
#define GIC_BIT(base_offset) \
    ((Xil_In32(gic_dist + (base_offset) + (gic_id / 32U) * 4U) >> (gic_id % 32U)) & 1U)

typedef struct {
    u32 dmacr, dmasr, da, length, gic_pending, gic_enabled;
} dma_snapshot_t;

static void dma_snapshot(dma_snapshot_t *s) {
    s->dmacr = Xil_In32(S2MM_REG(XAXIDMA_CR_OFFSET));
    s->dmasr = Xil_In32(S2MM_REG(XAXIDMA_SR_OFFSET));
    s->da = Xil_In32(S2MM_REG(XAXIDMA_DESTADDR_OFFSET));
    s->length = Xil_In32(S2MM_REG(XAXIDMA_BUFFLEN_OFFSET));
    s->gic_pending = GIC_BIT(0x200U);
    s->gic_enabled = GIC_BIT(0x100U);
}

static void dma_snapshot_print(const char *label, const dma_snapshot_t *s) {
    xil_printf("DMA: %s CR=0x%08x SR=0x%08x DA=0x%08x LENGTH=0x%08x "
               "GIC id=%u enabled=%u pending=%u\r\n",
               label, (unsigned int)s->dmacr, (unsigned int)s->dmasr, (unsigned int)s->da,
               (unsigned int)s->length, (unsigned int)gic_id, (unsigned int)s->gic_enabled,
               (unsigned int)s->gic_pending);
}
/*-----------------------------------------------*/

// Critical sections preserve the caller's previous interrupt state
static u32 lock_irq(void) {
    u32 cpsr = mfcpsr();
    Xil_ExceptionDisableMask(XIL_EXCEPTION_IRQ);
    dmb();
    return cpsr;
}

static void unlock_irq(u32 cpsr) {
    dmb();
    if (!(cpsr & 0x80U)) {
        Xil_ExceptionEnableMask(XIL_EXCEPTION_IRQ);
    }
}
/*-----------------------------------------------*/

// DMA producer: arm a free slot and publish completed blocks from the ISR
static int arm_slot(void) {
    u8 *p = buffers[produced % CAPTURE_SLOTS];

    Xil_DCacheFlushRange((INTPTR)p, RX_LENGTH);
    arm_started = capture_now();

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
    if (!running) {
        return; // late or spurious event after the run ended: acknowledge only
    }
    if (irq & XAXIDMA_IRQ_ERROR_MASK) {
        fault = 2;
        running = 0;
        return;
    }
    if (!(irq & XAXIDMA_IRQ_IOC_MASK)) {
        return;
    }
    dmb();

    // Direct-register mode: LENGTH now holds the bytes actually received.
    // Read it before arm_slot() reprograms the register.
    u32 received = Xil_In32(S2MM_REG(XAXIDMA_BUFFLEN_OFFSET));
    if (trace_count < TRACE_EVENTS) {
        XTime now;
        now = capture_now();
        trace_us[trace_count] = (u32)(((u64)(now - run_started) * 1000000U) / COUNTS_PER_SECOND);
        trace_len[trace_count] = received;
        trace_count++;
    }
    if (received != RX_LENGTH) {
        last_short_length = received;
        // Only the first transfer of a run may be short (the tail of a packet
        // already in flight when it was armed). It ends at TLAST, so the next
        // transfer starts on a packet boundary and must be exactly RX_LENGTH;
        // anything else means PL packet size != RX_LENGTH.
        if (aligned || resynced) {
            fault = 4;
            running = 0;
            return;
        }
        // Drop the tail and re-arm the same slot, now aligned to the next packet.
        resynced++;
        if (stop_requested) {
            running = 0;
            return;
        }
        if (arm_slot() != XST_SUCCESS) {
            fault = 2;
            running = 0;
        }
        return;
    }
    aligned = 1;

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

    capture_clock_init();

    gic_dist = cfg->IntrParent;
    gic_id = XGet_IntrId(cfg->IntrId[0]) + XGet_IntrOffset(cfg->IntrId[0]);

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
    aligned = 0;
    resynced = 0;
    last_short_length = 0;
    foreground_events = 0;
    framing_reported = 0;
    trace_count = 0;
    trace_printed = 0;
    run_started = capture_now();
    XAxiDma_IntrAckIrq(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_IntrEnable(&dma, (XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK),
                       XAXIDMA_DEVICE_TO_DMA);
    running = 1;
    status = arm_slot();
    if (status != XST_SUCCESS) {
        running = 0;
        fault = 2;
    }
    dma_snapshot_t armed;
    dma_snapshot(&armed);
    unlock_irq(key);

    dma_snapshot_print(status == XST_SUCCESS ? "first arm" : "first arm FAILED", &armed);
    return status;
}

void capture_request_stop(void) {
    u32 key = lock_irq();

    if (running && !stop_requested) {
        stop_started = capture_now();
        stop_requested = 1;
    }

    unlock_irq(key);
}

void capture_service(void) {
    XTime now;
    u32 key;
    u32 timed_out = 0;
    dma_snapshot_t stalled;
    u32 stalled_produced = 0, stalled_resynced = 0, stalled_short = 0;
    u32 serviced = 0, serviced_count = 0;

    while (trace_printed < trace_count) {
        xil_printf("DMA: completion %u at %u us after Start, %u bytes\r\n",
                   (unsigned int)trace_printed, (unsigned int)trace_us[trace_printed],
                   (unsigned int)trace_len[trace_printed]);
        trace_printed++;
    }

    if (fault == 4 && !framing_reported) {
        framing_reported = 1;
        xil_printf("DMA: packet length %u bytes != RX_LENGTH %u; PL PACKET_LEN x beat "
                   "bytes must equal RX_LENGTH (published=%u)\r\n",
                   (unsigned int)last_short_length, (unsigned int)RX_LENGTH,
                   (unsigned int)produced);
    }

    key = lock_irq();

    if (!running) {
        unlock_irq(key);
        return;
    }

    // A completion or error the ISR has not taken yet. IRQs are masked here, so
    // the ISR cannot run concurrently; if it enters later it finds the status
    // already acknowledged and returns without doing anything.
    serviced = XAxiDma_IntrGetIrq(&dma, XAXIDMA_DEVICE_TO_DMA) &
               (XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK);
    if (serviced) {
        foreground_events++;
        serviced_count = foreground_events;
        capture_irq(&dma);
        if (!running) {
            unlock_irq(key);
            if (serviced_count <= FOREGROUND_EVENT_PRINTS) {
                xil_printf("DMA: foreground serviced pending S2MM event 0x%08x (#%u)\r\n",
                           (unsigned int)serviced, (unsigned int)serviced_count);
            }
            return;
        }
    }

    now = capture_now();

    u64 stall_limit =
        ((u64)COUNTS_PER_SECOND * DMA_STALL_TIMEOUT_MS) / 1000U;

    u64 stop_limit =
        ((u64)COUNTS_PER_SECOND * DMA_STOP_TIMEOUT_MS) / 1000U;

    if ((now - arm_started >= stall_limit) ||
        (stop_requested && now - stop_started >= stop_limit)) {

        // Record the channel as the stall left it, before masking anything.
        dma_snapshot(&stalled);
        stalled_produced = produced;
        stalled_resynced = resynced;
        stalled_short = last_short_length;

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

    if (serviced && serviced_count <= FOREGROUND_EVENT_PRINTS) {
        xil_printf("DMA: foreground serviced pending S2MM event 0x%08x (#%u)\r\n",
                   (unsigned int)serviced, (unsigned int)serviced_count);
    }

    if (timed_out) {
        xil_printf("DMA: timeout detected, published=%u resynced=%u last_short=%u "
                   "foreground_events=%u\r\n",
                   (unsigned int)stalled_produced, (unsigned int)stalled_resynced,
                   (unsigned int)stalled_short, (unsigned int)foreground_events);
        dma_snapshot_print("timeout", &stalled);
        if (stalled.dmasr & XAXIDMA_IRQ_ERROR_MASK) {
            xil_printf("DMA: error latched (DMASR bits 4-6 name the cause)\r\n");
        } else if (stalled.dmasr & XAXIDMA_IRQ_IOC_MASK) {
            xil_printf("DMA: completion latched but ISR did not run\r\n");
        } else {
            xil_printf("DMA: no completion latched; S2MM never saw TLAST\r\n");
        }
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
