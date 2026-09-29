#include "xaxidma.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xstatus.h"
#include <xaxidma_hw.h>
#include "xil_cache.h"
#include "xil_io.h"

#define RX_LENGTH 192

XAxiDma AxiDma;

int main(void)
{

    XAxiDma_Config *CfgPtr;
    int Status;

    xil_printf("DMA testing starting...\r\n");
    CfgPtr = XAxiDma_LookupConfig(XPAR_XAXIDMA_0_BASEADDR);

    if (CfgPtr == NULL){
        xil_printf("DMA config not found\r\n");
        return XST_FAILURE;
    }

    Status = XAxiDma_CfgInitialize(&AxiDma, CfgPtr);

    if (Status != XST_SUCCESS){
        xil_printf("DMA initialization failed: %d\r\n", Status);
        return XST_FAILURE;
    }

    xil_printf("DMA initialized successfully.\r\n");

    //////////////////////////////////////////////////////////

    u8 RxBuffer[RX_LENGTH] __attribute__((aligned(64)));

    for (int i = 0 ; i < RX_LENGTH; i++){
        RxBuffer[i] = 0xAA;
    }

    Xil_DCacheFlushRange((INTPTR)RxBuffer, RX_LENGTH);
    
    Status = XAxiDma_SimpleTransfer(
        &AxiDma,
        (UINTPTR)RxBuffer,
        RX_LENGTH,
        XAXIDMA_DEVICE_TO_DMA
    );

    if (Status != XST_SUCCESS){

        xil_printf("ERROR: S2MM failed to arm,.\r\n");
        return XST_FAILURE;

    }
    
    xil_printf("S2MM transfer succcessfully started.\r\n");

    while (XAxiDma_Busy(&AxiDma, XAXIDMA_DEVICE_TO_DMA)){        
    }   
    
    xil_printf("DMA transfer complete.\r\n");

    xil_printf("S2MM_LENGTH: %d\r\n",
        Xil_In32(XPAR_AXI_DMA_0_BASEADDR + 0x58));

    Xil_DCacheInvalidateRange(
        (INTPTR)RxBuffer, 
        RX_LENGTH
    );

    for (int i = 0; i < RX_LENGTH; i++) {
        xil_printf("%02x ", RxBuffer[i]);
    }
    xil_printf("\r\n");

    while (1) {
        
    }

    return XST_SUCCESS;
}