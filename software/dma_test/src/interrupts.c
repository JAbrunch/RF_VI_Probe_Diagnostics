#include "interrupts.h"

#include "xinterrupt_wrap.h"
#include "xstatus.h"


int interrupts_connect(
    void *driver_instance,
    void *interrupt_handler,
    u32 interrupt_id,
    UINTPTR interrupt_parent
)
{
    int Status;

    Status =
        XSetupInterruptSystem(
            driver_instance,
            interrupt_handler,
            interrupt_id,
            interrupt_parent,
            XINTERRUPT_DEFAULT_PRIORITY
        );

    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    return XST_SUCCESS;
}


int interrupts_disconnect(
    u32 interrupt_id,
    UINTPTR interrupt_parent
)
{
    return XDisconnectInterruptCntrl(
        interrupt_id,
        interrupt_parent
    );
}