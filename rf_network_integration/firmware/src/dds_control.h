#ifndef DDS_CONTROL_H
#define DDS_CONTROL_H

#include "xil_types.h"

u32 dds_frequency_to_pinc(u32 frequency_hz);
int dds_set_frequency(u32 frequency_hz);
void stream_gate_set(u32 enable);

#endif
