#ifndef DSP_PROCESSING_H
#define DSP_PROCESSING_H

#include "xil_types.h"
#include "zmod_calibration.h"

typedef enum
{
    DSP_CHANNEL_VOLTAGE = 1,
    DSP_CHANNEL_CURRENT = 2
} dsp_channel_t;

typedef struct
{
    u32 adc_peak_raw_mcodes;
    u32 adc_peak_cal_mcodes;
    u32 vpeak_uV;
    u32 vpp_uV;
    u32 vrms_uV;
    s32 phase_mdeg;
} calibrated_sample_t;

void dsp_unpack_cordic_record(
    const u8 *sample,
    u64 *raw_magnitude,
    s64 *raw_phase
);

void dsp_calibrate_sample(
    u64 raw_magnitude,
    s64 raw_phase,
    dsp_channel_t channel,
    const zmod_factory_cal_t *zmod_cal,
    calibrated_sample_t *result
);

s32 dsp_wrap_phase_mdeg(s32 phase_mdeg);

s32 dsp_phase_difference_mdeg(
    s32 voltage_phase_mdeg,
    s32 current_phase_mdeg
);

s32 dsp_channel_skew_mdeg(u32 frequency_hz);

s32 dsp_correct_vi_phase_mdeg(
    s32 raw_vi_phase_mdeg,
    u32 frequency_hz
);

void dsp_print_channel(
    const char *name,
    const calibrated_sample_t *result
);

void dsp_print_phase(
    const char *name,
    s32 phase_mdeg
);

#endif
