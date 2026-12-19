#ifndef XIL_CACHE_H
#define XIL_CACHE_H
#include "xil_types.h"
void Xil_DCacheFlushRange(INTPTR addr, u32 len);
void Xil_DCacheInvalidateRange(INTPTR addr, u32 len);
#endif
