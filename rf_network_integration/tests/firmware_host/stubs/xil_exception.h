#ifndef XIL_EXCEPTION_H
#define XIL_EXCEPTION_H
#include "xil_types.h"
#define XIL_EXCEPTION_IRQ 0x80U
void Xil_ExceptionDisableMask(u32 mask);
void Xil_ExceptionEnableMask(u32 mask);
#endif
