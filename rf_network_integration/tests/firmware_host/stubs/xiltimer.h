#ifndef XILTIMER_H
#define XILTIMER_H
#include "xil_types.h"
typedef u64 XTime;
#define COUNTS_PER_SECOND 333333333U
void XTime_GetTime(XTime *t);
#endif
