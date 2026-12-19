#ifndef XPSEUDO_ASM_H
#define XPSEUDO_ASM_H
#include "xil_types.h"
u32 stub_mfcpsr(void);
#define mfcpsr() stub_mfcpsr()
#define dmb() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif
