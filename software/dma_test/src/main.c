#include "xaxidma.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xstatus.h"
#include <xaxidma_hw.h>
#include "xil_cache.h"
#include "xil_io.h"

void unpack(const u8 *sample, u64 *raw_magnitude, s64 *raw_phase);

void unpack(const u8 *sample, u64 *raw_magnitude, s64 *raw_phase){

    u64 phase_temp = 0;

    *raw_magnitude = (u64)sample[0] 
                    | ((u64)sample[1] << 8)
                    | ((u64)sample[2] << 16)
                    | ((u64)sample[3] << 24)
                    | ((u64)sample[4] << 32)
                    | ((u64)sample[5] << 40);

    phase_temp= (u64)sample[6] 
                    | ((u64)sample[7] << 8)
                    | ((u64)sample[8] << 16)
                    | ((u64)sample[9] << 24)
                    | ((u64)sample[10] << 32)
                    | ((u64)sample[11] << 40);

    if (phase_temp & (1ULL << 47)){

        phase_temp |= 0xFFFF000000000000ULL;
    }

    *raw_phase = (s64)phase_temp;                

}


// ============================================================
// DMA Test Configuration
// ============================================================

// 4096 packetizer samples × 12 bytes/sample = 49152 bytes
#define RX_LENGTH 49152

XAxiDma AxiDma;


// ========================================================
// Prepare DMA Receive Buffer
// ========================================================

u8 RxBuffer[RX_LENGTH] __attribute__((aligned(64)));

int main(void)
{
    XAxiDma_Config *CfgPtr;
    int Status;


    // ========================================================
    // Initialize AXI DMA
    // ========================================================

    xil_printf("DMA testing starting...\r\n");
    
    Xil_Out32(XPAR_STREAM_ENABLE_BASEADDR, 0);

    CfgPtr = XAxiDma_LookupConfig(XPAR_XAXIDMA_0_BASEADDR);

    if (CfgPtr == NULL) {
        xil_printf("DMA config not found\r\n");
        return XST_FAILURE;
    }

    Status = XAxiDma_CfgInitialize(&AxiDma, CfgPtr);

    if (Status != XST_SUCCESS) {
        xil_printf("DMA initialization failed: %d\r\n", Status);
        return XST_FAILURE;
    }

    xil_printf("DMA initialized successfully.\r\n");


    // ========================================================
    // Disable FPGA AXI Stream Path
    // ========================================================
    //
    // Keep the AXIS gate closed while the S2MM DMA transfer is
    // being configured. This prevents stream data from reaching
    // the DMA before the receive transaction has been armed.
    // ========================================================

    xil_printf("About to access GPIO...\r\n");

    Xil_Out32(XPAR_STREAM_ENABLE_BASEADDR, 0);

    xil_printf("GPIO write completed.\r\n");



    // Fill the buffer with a known value so incomplete DMA writes
    // can be identified by any remaining 0xAA bytes.
    for (int i = 0; i < RX_LENGTH; i++) {
        RxBuffer[i] = 0xAA;
    }

    // Ensure the initialized buffer contents are written to DDR
    // before the DMA begins accessing the same memory region.
    Xil_DCacheFlushRange((INTPTR)RxBuffer, RX_LENGTH);


    // ========================================================
    // Arm S2MM DMA Transfer
    // ========================================================

    Status = XAxiDma_SimpleTransfer(
        &AxiDma,
        (UINTPTR)RxBuffer,
        RX_LENGTH,
        XAXIDMA_DEVICE_TO_DMA
    );

    if (Status != XST_SUCCESS) {
        xil_printf("ERROR: S2MM failed to arm.\r\n");
        return XST_FAILURE;
    }

    xil_printf("S2MM transfer successfully started.\r\n");


    // ========================================================
    // Enable FPGA Stream
    // ========================================================
    //
    // The DMA is now armed and ready to receive data, so the
    // AXIS gate can be opened.
    // ========================================================

    Xil_Out32(XPAR_STREAM_ENABLE_BASEADDR, 1);


    // ========================================================
    // Wait for DMA Transfer Completion
    // ========================================================

    while (XAxiDma_Busy(&AxiDma, XAXIDMA_DEVICE_TO_DMA)) {
    }


    // ========================================================
    // Disable FPGA Stream
    // ========================================================

    Xil_Out32(XPAR_STREAM_ENABLE_BASEADDR, 0);

    xil_printf("DMA transfer complete.\r\n");


    // ========================================================
    // Check Actual S2MM Transfer Length
    // ========================================================

    xil_printf(
        "S2MM_LENGTH: %d\r\n",
        Xil_In32(XPAR_AXI_DMA_0_BASEADDR + 0x58)
    );


    // ========================================================
    // Invalidate CPU Cache Before Reading DMA Data
    // ========================================================
    //
    // DMA writes directly to DDR, bypassing the ARM data cache.
    // Invalidating this range forces the CPU to read the newly
    // written DMA data from memory.
    // ========================================================

    Xil_DCacheInvalidateRange(
        (INTPTR)RxBuffer,
        RX_LENGTH
    );


    // ========================================================
    // Print Received DMA Buffer
    // ========================================================

    // for (int i = 0; i < 100; i++) {
    //     xil_printf("%02x ", RxBuffer[i]);
    // }

    // xil_printf("\r\n");
u64 raw_magnitude;
s64 raw_phase;

for (int start = 8; start <= 56; start += 12) {

    xil_printf("Sample starting at RxBuffer[%d]\r\n", start);

    for (int i = start; i < start + 12; i++) {
        xil_printf("%02x ", RxBuffer[i]);
    }

    xil_printf("\r\n");

    unpack(
        &RxBuffer[start],
        &raw_magnitude,
        &raw_phase
    );

    xil_printf(
        "Magnitude raw: 0x%08x%08x\r\n",
        (u32)(raw_magnitude >> 32),
        (u32)(raw_magnitude & 0xFFFFFFFF)
    );

    xil_printf(
        "Phase raw:     0x%08x%08x\r\n\r\n",
        (u32)(((u64)raw_phase) >> 32),
        (u32)((u64)raw_phase & 0xFFFFFFFF)
    );
}

    // ========================================================
    // Hold Program
    // ========================================================

    while (1) {
    }

    return XST_SUCCESS;
}