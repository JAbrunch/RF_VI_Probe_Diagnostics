#ifndef ZMOD_CALIBRATION_H
#define ZMOD_CALIBRATION_H

#include "xil_types.h"

typedef struct {
    float ch1_cg;
    float ch1_ca;
    float ch2_cg;
    float ch2_ca;
    u8 zmod_addr;
    int valid;
} zmod_factory_cal_t;

int zmod_read_factory_calibration(zmod_factory_cal_t *cal);

#endif
