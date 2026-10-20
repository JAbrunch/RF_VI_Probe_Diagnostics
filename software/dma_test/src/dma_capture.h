#ifndef DMA_CAPTURE_H
#define DMA_CAPTURE_H

#include "xil_types.h"

int dma_capture_init(void);
int dma_capture_start(void);
int dma_capture_service(void);
const u8 *dma_capture_buffer(void);

#endif
