#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include "xil_types.h"

int interrupts_connect(
    void *driver_instance,
    void *interrupt_handler,
    u32 interrupt_id,
    UINTPTR interrupt_parent
);

int interrupts_disconnect(
    u32 interrupt_id,
    UINTPTR interrupt_parent
);

#endif