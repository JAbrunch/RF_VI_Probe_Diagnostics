#ifndef XAXIDMA_H
#define XAXIDMA_H
#include "xil_types.h"
#include "xaxidma_hw.h"
typedef struct {
    UINTPTR BaseAddr;
    u32 IntrId[1];
    UINTPTR IntrParent;
} XAxiDma_Config;
typedef struct {
    UINTPTR RegBase;
    int HasSg;
} XAxiDma;
XAxiDma_Config *XAxiDma_LookupConfig(UINTPTR base);
int XAxiDma_CfgInitialize(XAxiDma *dma, XAxiDma_Config *cfg);
int XAxiDma_SimpleTransfer(XAxiDma *dma, UINTPTR addr, u32 length, int direction);
u32 XAxiDma_IntrGetIrq(XAxiDma *dma, int direction);
void XAxiDma_IntrAckIrq(XAxiDma *dma, u32 mask, int direction);
void XAxiDma_IntrEnable(XAxiDma *dma, u32 mask, int direction);
void XAxiDma_IntrDisable(XAxiDma *dma, u32 mask, int direction);
#define XAxiDma_HasSg(d) ((d)->HasSg)
#endif
