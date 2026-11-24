#ifndef CAPTURE_RING_H
#define CAPTURE_RING_H
#include "xil_types.h"
#include "app_config.h"
#define CAPTURE_SLOTS 8U
typedef struct {
    const u8 *data;
    u64 sequence;
    u64 first_record;
} capture_block_t;
int capture_init(void);
int capture_start(void);
void capture_request_stop(void);
int capture_running(void);
int capture_peek(capture_block_t *out);
void capture_release(void);
void capture_discard(void); // only when stopped
u32 capture_fault(void);    // 1 = ring exhausted, 2 = DMA error
u32 capture_completed(void);
u32 capture_queued(void);
void capture_service(void);
#endif
