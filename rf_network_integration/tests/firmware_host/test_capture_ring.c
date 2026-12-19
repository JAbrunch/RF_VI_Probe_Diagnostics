/*
 * Host harness for firmware/src/capture_ring.c.
 *
 * Models the S2MM direct-register channel of the active export (axi_dma 7.1,
 * simple mode, 17-bit length) closely enough to exercise the ISR/foreground
 * contract: arming, IOC with the received byte count, error, IRQ masking, the
 * stall watchdog and the GIC pending bit. Each scenario runs in its own
 * process because capture_ring.c keeps file-scope state.
 *
 * Build: see tests/test_firmware_capture.py
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "capture_ring.h"
#include "xaxidma.h"
#include "xil_io.h"
#include "xiltimer.h"
#include "xstatus.h"

/* ---------------- DMA / GIC / CPU model ---------------- */

#define DMA_BASE 0x40400000U
#define GIC_DIST 0xF8F01000U
#define DMA_GIC_ID 61U /* SPI 29 = IRQ_F2P[0] */
#define SR_IDLE 0x2U

static struct {
    u32 dmacr, dmasr, da, length;
    int armed;
    int arm_count;
    int gic_pending;
    int irq_masked;
    XTime now;      /* elapsed CPU_CLK/2 counts since power-on */
    u32 gt_ctrl;    /* global timer control register */
    void (*handler)(void *);
    void *handler_arg;
    char log[8192];
    size_t log_used;
} m;

static XAxiDma_Config config = {DMA_BASE, {0x401dU}, GIC_DIST};

XAxiDma_Config *XAxiDma_LookupConfig(UINTPTR base) {
    return base == DMA_BASE ? &config : NULL;
}

int XAxiDma_CfgInitialize(XAxiDma *dma, XAxiDma_Config *cfg) {
    dma->RegBase = cfg->BaseAddr;
    dma->HasSg = 0;
    m.dmacr = 0x00010002U; /* reset value: IRQThreshold=1, halted */
    m.dmasr = 0x00000001U;
    return XST_SUCCESS;
}

int XAxiDma_SimpleTransfer(XAxiDma *dma, UINTPTR addr, u32 length, int direction) {
    (void)dma;
    (void)direction;
    if (m.armed || length == 0 || length > 0x1FFFFU) {
        return XST_FAILURE;
    }
    m.dmacr |= 1U;
    m.dmasr &= ~(SR_IDLE | 1U);
    m.da = (u32)addr;
    m.length = length;
    m.armed = 1;
    m.arm_count++;
    return XST_SUCCESS;
}

u32 XAxiDma_IntrGetIrq(XAxiDma *dma, int direction) {
    (void)dma;
    (void)direction;
    return m.dmasr & XAXIDMA_IRQ_ALL_MASK;
}

void XAxiDma_IntrAckIrq(XAxiDma *dma, u32 mask, int direction) {
    (void)dma;
    (void)direction;
    m.dmasr &= ~(mask & XAXIDMA_IRQ_ALL_MASK);
    if (!(m.dmasr & m.dmacr & XAXIDMA_IRQ_ALL_MASK)) {
        m.gic_pending = 0; /* level-sensitive line drops */
    }
}

void XAxiDma_IntrEnable(XAxiDma *dma, u32 mask, int direction) {
    (void)dma;
    (void)direction;
    m.dmacr |= mask & XAXIDMA_IRQ_ALL_MASK;
}

void XAxiDma_IntrDisable(XAxiDma *dma, u32 mask, int direction) {
    (void)dma;
    (void)direction;
    m.dmacr &= ~(mask & XAXIDMA_IRQ_ALL_MASK);
}

u32 Xil_In32(UINTPTR addr) {
    switch (addr) {
    case DMA_BASE + 0x30U: return m.dmacr;
    case DMA_BASE + 0x34U: return m.dmasr;
    case DMA_BASE + 0x48U: return m.da;
    case DMA_BASE + 0x58U: return m.length;
    case GIC_DIST + 0x200U + (DMA_GIC_ID / 32U) * 4U:
        return m.gic_pending ? (1U << (DMA_GIC_ID % 32U)) : 0U;
    case GIC_DIST + 0x100U + (DMA_GIC_ID / 32U) * 4U:
        return 1U << (DMA_GIC_ID % 32U);
    /* ARM global timer: 64-bit up-counter, CPU_CLK/2, runs only when enabled */
    case 0xF8F00200U: return m.gt_ctrl & 1U ? (u32)m.now : 0U;
    case 0xF8F00204U: return m.gt_ctrl & 1U ? (u32)(m.now >> 32) : 0U;
    case 0xF8F00208U: return m.gt_ctrl;
    default:
        fprintf(stderr, "unmodelled read 0x%08lx\n", (unsigned long)addr);
        exit(90);
    }
}

void Xil_Out32(UINTPTR addr, u32 value) {
    if (addr == 0xF8F00208U) {
        m.gt_ctrl = value;
    }
}

void Xil_DCacheFlushRange(INTPTR addr, u32 len) {
    (void)addr;
    (void)len;
}

void Xil_DCacheInvalidateRange(INTPTR addr, u32 len) {
    (void)addr;
    (void)len;
}

void Xil_ExceptionDisableMask(u32 mask) {
    (void)mask;
    m.irq_masked = 1;
}

void Xil_ExceptionEnableMask(u32 mask) {
    (void)mask;
    m.irq_masked = 0;
}

u32 stub_mfcpsr(void) {
    return m.irq_masked ? 0x80U : 0U;
}

/* What the 2025.1 xiltimer BSP really returns with XSLEEPTIMER_IS_SCUTIMER:
 * the raw SCU private-timer value, a 32-bit DOWN-counter. */
void XTime_GetTime(XTime *t) {
    *t = (u32)(0xFFFFFFFFU - (u32)m.now);
}

void xil_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(m.log + m.log_used, sizeof(m.log) - m.log_used, fmt, ap);
    va_end(ap);
    if (n > 0) {
        m.log_used += (size_t)n;
        if (m.log_used >= sizeof(m.log)) {
            m.log_used = sizeof(m.log) - 1;
        }
    }
}

int interrupts_connect(void *driver_instance, void *interrupt_handler, u32 interrupt_id,
                       UINTPTR interrupt_parent) {
    (void)interrupt_id;
    (void)interrupt_parent;
    m.handler = (void (*)(void *))interrupt_handler;
    m.handler_arg = driver_instance;
    return XST_SUCCESS;
}

int interrupts_disconnect(u32 interrupt_id, UINTPTR interrupt_parent) {
    (void)interrupt_id;
    (void)interrupt_parent;
    return XST_SUCCESS;
}

/* Raise the S2MM line; deliver it to the CPU only if asked (models a lost IRQ). */
static void raise_irq(u32 status_bits, int deliver) {
    m.dmasr |= status_bits;
    if (m.dmasr & m.dmacr & XAXIDMA_IRQ_ALL_MASK) {
        m.gic_pending = 1;
        if (deliver && !m.irq_masked) {
            m.irq_masked = 1;
            m.handler(m.handler_arg);
            m.irq_masked = 0;
        }
    }
}

/* The stream delivered `bytes` and TLAST; the channel completes and goes idle. */
static void complete(u32 bytes, int deliver) {
    if (!m.armed) {
        fprintf(stderr, "completion without an armed transfer\n");
        exit(91);
    }
    m.armed = 0;
    m.length = bytes;
    m.dmasr |= SR_IDLE;
    raise_irq(XAXIDMA_IRQ_IOC_MASK, deliver);
}

static void advance_ms(u32 ms) {
    m.now += (XTime)COUNTS_PER_SECOND * ms / 1000U;
}

/* ---------------- assertions ---------------- */

static const char *current;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            fprintf(stderr, "[%s] line %d: CHECK(%s) failed\n--- UART ---\n%s\n", current, \
                    __LINE__, #cond, m.log);                                              \
            exit(1);                                                                      \
        }                                                                                 \
    } while (0)

static void begin(void) {
    CHECK(capture_init() == XST_SUCCESS);
    CHECK(m.handler != NULL);
    m.log_used = 0;
    m.log[0] = 0;
}

static u32 slot_addr(capture_block_t *b) {
    return (u32)(UINTPTR)b->data;
}

static void drain(u32 expected_first_sequence, u32 count) {
    capture_block_t b;
    for (u32 i = 0; i < count; i++) {
        CHECK(capture_peek(&b));
        CHECK(b.sequence == expected_first_sequence + i);
        CHECK(b.first_record == b.sequence * (RX_LENGTH / RECORD_BYTES));
        capture_release();
    }
    CHECK(!capture_peek(&b));
}

/* ---------------- scenarios ---------------- */

/* Gate is tied high in the export, so the first arm lands mid-packet and the
 * first IOC carries only the tail of that packet. It must not be published. */
static void partial_first_block_is_not_published(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    u32 first_da = m.da;
    CHECK(m.length == RX_LENGTH);

    complete(40008U, 1);
    CHECK(capture_completed() == 0);
    CHECK(capture_queued() == 0);
    CHECK(capture_fault() == 0);
    CHECK(capture_running());
    CHECK(m.armed);
    CHECK(m.da == first_da); /* same slot re-armed */
    CHECK(m.length == RX_LENGTH);

    complete(RX_LENGTH, 1);
    CHECK(capture_completed() == 1);
    capture_block_t b;
    CHECK(capture_peek(&b));
    CHECK(b.sequence == 0 && b.first_record == 0);
    CHECK(slot_addr(&b) == first_da);
}

/* PL packet = 4096 x 12 B (Sep 29 export 5a40eb, single 96-bit channel):
 * every TLAST arrives at 49,152 bytes. Must fault, not discard forever. */
static void half_size_packets_fault_as_framing(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(49152U - 4800U, 1); /* mid-packet tail */
    CHECK(capture_running() && capture_fault() == 0);
    complete(49152U, 1);         /* first aligned packet is still short */
    CHECK(capture_fault() == 4);
    CHECK(!capture_running());
    CHECK(capture_completed() == 0);
    capture_service();
    CHECK(strstr(m.log, "DMA: packet length 49152 bytes != RX_LENGTH 98304") != NULL);
}

/* PL packet larger than RX_LENGTH: S2MM fills the buffer before TLAST and
 * raises DMAIntErr (DMASR bit 4) with the error IRQ. */
static void oversize_packets_fault_as_dma_error(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    m.armed = 0;
    m.length = RX_LENGTH;
    m.dmasr |= 0x00000011U; /* DMAIntErr | Halted */
    raise_irq(XAXIDMA_IRQ_ERROR_MASK, 1);
    CHECK(capture_fault() == 2);
    CHECK(capture_completed() == 0);
}

/* Packet == RX_LENGTH but first arm lands mid-packet: one drop, then steady. */
static void matching_packets_after_one_resync(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(RX_LENGTH - 24U * 1000U, 1);
    for (int i = 0; i < 4; i++) {
        complete(RX_LENGTH, 1);
    }
    CHECK(capture_fault() == 0);
    CHECK(capture_completed() == 4);
    drain(0, 4);
}

static void full_blocks_advance_in_order(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    for (int i = 0; i < 3; i++) {
        complete(RX_LENGTH, 1);
    }
    CHECK(capture_completed() == 3);
    CHECK(capture_queued() == 3);
    CHECK(capture_fault() == 0);
    drain(0, 3);
}

static void short_block_after_alignment_faults(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(RX_LENGTH, 1);
    complete(RX_LENGTH - 24U, 1);
    CHECK(capture_completed() == 1);
    CHECK(capture_fault() == 4);
    CHECK(!capture_running());
    CHECK(!m.armed);
}

static void dma_error_faults(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    raise_irq(XAXIDMA_IRQ_ERROR_MASK, 1);
    CHECK(capture_fault() == 2);
    CHECK(!capture_running());
}

static void stop_then_restart_reuses_slot_and_irq(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    u32 slot0 = m.da;
    complete(RX_LENGTH, 1);
    capture_request_stop();
    complete(RX_LENGTH, 1); /* in-flight block finishes, no re-arm */
    CHECK(!capture_running());
    CHECK(!m.armed);
    CHECK(capture_fault() == 0);
    CHECK(capture_completed() == 2);
    drain(0, 2);
    CHECK(m.gic_pending == 0);

    CHECK(capture_start() == XST_SUCCESS);
    CHECK(m.da == slot0);
    CHECK((m.dmacr & (XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK)) ==
          (XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK));
    complete(RX_LENGTH, 1);
    CHECK(capture_completed() == 1);
    drain(0, 1);
}

/* An event latched after the run ended is acknowledged but changes nothing. */
static void late_event_after_stop_is_ignored(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(RX_LENGTH, 1);
    capture_request_stop();
    complete(RX_LENGTH, 1);
    CHECK(!capture_running() && capture_completed() == 2);
    raise_irq(XAXIDMA_IRQ_IOC_MASK, 1);
    CHECK(capture_completed() == 2);
    CHECK(capture_fault() == 0);
    CHECK(!m.armed);
    CHECK((m.dmasr & XAXIDMA_IRQ_ALL_MASK) == 0);
}

static void start_refused_while_blocks_queued(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(RX_LENGTH, 1);
    capture_request_stop();
    complete(RX_LENGTH, 1);
    CHECK(capture_start() == XST_FAILURE);
}

/* Board symptom: armed, no beats, no IOC. The watchdog report must show the
 * registers as the stall left them, before it masks the interrupt. */
static void stall_reports_registers_before_masking(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    advance_ms(DMA_STALL_TIMEOUT_MS - 1U);
    capture_service();
    CHECK(capture_running());
    advance_ms(2U);
    capture_service();
    CHECK(!capture_running());
    CHECK(capture_fault() == 3);
    CHECK((m.dmacr & XAXIDMA_IRQ_ALL_MASK) == 0); /* masked afterwards */
    CHECK(strstr(m.log, "DMA: timeout CR=0x00015003") != NULL);
    CHECK(strstr(m.log, "SR=0x00000000") != NULL);
    CHECK(strstr(m.log, "foreground serviced") == NULL);
    CHECK(strstr(m.log, "no completion latched") != NULL);
}

/* Completion happened but the CPU never took the interrupt: the main loop
 * services it, publishes the block, re-arms, and says so on UART. */
static void foreground_services_lost_completion(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    for (int i = 0; i < 3; i++) {
        complete(RX_LENGTH, 0);
        CHECK(m.gic_pending == 1);
        capture_service();
        CHECK(m.gic_pending == 0);
        CHECK(m.armed);
    }
    CHECK(capture_completed() == 3);
    CHECK(capture_fault() == 0);
    CHECK(strstr(m.log, "DMA: foreground serviced pending S2MM event 0x00001000 (#1)") != NULL);
    CHECK(strstr(m.log, "(#3)") != NULL);
    drain(0, 3);
}

/* Normal IRQ delivery leaves nothing for the main loop to do. */
static void delivered_irq_leaves_foreground_idle(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(RX_LENGTH, 1);
    capture_service();
    CHECK(capture_completed() == 1);
    CHECK(strstr(m.log, "foreground serviced") == NULL);
}

/* An undelivered error is still caught and stops the run as fault 2. */
static void foreground_services_lost_error(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    raise_irq(XAXIDMA_IRQ_ERROR_MASK, 0);
    capture_service();
    CHECK(capture_fault() == 2);
    CHECK(!capture_running());
    CHECK(strstr(m.log, "event 0x00004000") != NULL);
}

/* Stop with the final completion undelivered still finishes cleanly. */
static void foreground_completes_stop(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    complete(RX_LENGTH, 1);
    capture_request_stop();
    complete(RX_LENGTH, 0);
    capture_service();
    CHECK(!capture_running());
    CHECK(capture_fault() == 0);
    CHECK(capture_completed() == 2);
    CHECK(!m.armed);
}

/* Board run 2026-12-04: fault=3 within 0.5 s of Start because elapsed time was
 * computed from a down-counting timer. Normal time passing must not trip it. */
static void elapsed_time_does_not_trip_watchdog(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    for (int i = 0; i < 30; i++) {
        advance_ms(10U);
        capture_service();
        CHECK(capture_running());
        CHECK(capture_fault() == 0);
    }
    complete(RX_LENGTH, 1);
    CHECK(capture_completed() == 1);
}

static void first_arm_is_reported(void) {
    begin();
    CHECK(capture_start() == XST_SUCCESS);
    char expect[64];
    snprintf(expect, sizeof(expect), "DA=0x%08x", (unsigned)m.da);
    CHECK(strstr(m.log, "DMA: first arm") != NULL);
    CHECK(strstr(m.log, expect) != NULL);
    CHECK(strstr(m.log, "LENGTH=0x00018000") != NULL);
}

/* ---------------- runner ---------------- */

typedef struct {
    const char *name;
    void (*fn)(void);
} scenario_t;

#define S(f) {#f, f}
static const scenario_t scenarios[] = {
    S(partial_first_block_is_not_published),
    S(half_size_packets_fault_as_framing),
    S(oversize_packets_fault_as_dma_error),
    S(matching_packets_after_one_resync),
    S(full_blocks_advance_in_order),
    S(short_block_after_alignment_faults),
    S(dma_error_faults),
    S(stop_then_restart_reuses_slot_and_irq),
    S(late_event_after_stop_is_ignored),
    S(start_refused_while_blocks_queued),
    S(stall_reports_registers_before_masking),
    S(foreground_services_lost_completion),
    S(delivered_irq_leaves_foreground_idle),
    S(foreground_services_lost_error),
    S(foreground_completes_stop),
    S(elapsed_time_does_not_trip_watchdog),
    S(first_arm_is_reported),
};

int main(int argc, char **argv) {
    int failures = 0;
    for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); i++) {
        if (argc > 1 && strcmp(argv[1], scenarios[i].name) != 0) {
            continue;
        }
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0) {
            current = scenarios[i].name;
            scenarios[i].fn();
            exit(0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
        printf("%s %s\n", ok ? "PASS" : "FAIL", scenarios[i].name);
        failures += !ok;
    }
    return failures ? 1 : 0;
}
