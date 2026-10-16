#include "dsp_processing.h"
#include "app_config.h"
#include "xil_printf.h"

void dsp_unpack_cordic_record(
    const u8 *sample,
    u64 *raw_magnitude,
    s64 *raw_phase
)
{
    u64 phase_temp;

    *raw_magnitude =
          ((u64)sample[0])
        | ((u64)sample[1] << 8)
        | ((u64)sample[2] << 16)
        | ((u64)sample[3] << 24)
        | ((u64)sample[4] << 32)
        | ((u64)sample[5] << 40);

    phase_temp =
          ((u64)sample[6])
        | ((u64)sample[7] << 8)
        | ((u64)sample[8] << 16)
        | ((u64)sample[9] << 24)
        | ((u64)sample[10] << 32)
        | ((u64)sample[11] << 40);

    if (phase_temp & (1ULL << 47))
    {
        phase_temp |= 0xFFFF000000000000ULL;
    }

    *raw_phase = (s64)phase_temp;
}

void dsp_calibrate_sample(
    u64 raw_magnitude,
    s64 raw_phase,
    dsp_channel_t channel,
    const zmod_factory_cal_t *zmod_cal,
    calibrated_sample_t *result
)
{
    double combined_fir_gain;
    double adc_peak_raw;
    double zmod_gain_factor;
    double adc_peak_cal;
    double vpeak;
    double phase_deg;
    float cg;

    combined_fir_gain = FIR2_GAIN * FIR3_GAIN;

    adc_peak_raw =
        (double)raw_magnitude /
        (MAG_PER_ADC_PEAK_CODE * combined_fir_gain);

    if (zmod_cal != 0 && zmod_cal->valid)
    {
        if (channel == DSP_CHANNEL_VOLTAGE)
        {
            cg = zmod_cal->ch1_cg;
        }
        else
        {
            cg = zmod_cal->ch2_cg;
        }

        zmod_gain_factor =
            ZMOD_THEORETICAL_RANGE *
            (1.0 + (double)cg);
    }
    else
    {
        zmod_gain_factor = 1.0;
    }

    adc_peak_cal = adc_peak_raw * zmod_gain_factor;
    vpeak = adc_peak_cal / ADC_IDEAL_CODES_PER_VOLT;

    phase_deg =
        ((double)raw_phase / PHASE_SCALE) *
        180.0;

    result->adc_peak_raw_mcodes =
        (u32)(adc_peak_raw * 1000.0 + 0.5);

    result->adc_peak_cal_mcodes =
        (u32)(adc_peak_cal * 1000.0 + 0.5);

    result->vpeak_uV =
        (u32)(vpeak * 1000000.0 + 0.5);

    result->vpp_uV = result->vpeak_uV * 2U;

    result->vrms_uV =
        (u32)(
            vpeak *
            0.7071067811865475 *
            1000000.0 +
            0.5
        );

    if (phase_deg >= 0.0)
    {
        result->phase_mdeg =
            (s32)(phase_deg * 1000.0 + 0.5);
    }
    else
    {
        result->phase_mdeg =
            (s32)(phase_deg * 1000.0 - 0.5);
    }
}

s32 dsp_wrap_phase_mdeg(s32 phase_mdeg)
{
    while (phase_mdeg >= 180000)
    {
        phase_mdeg -= 360000;
    }

    while (phase_mdeg < -180000)
    {
        phase_mdeg += 360000;
    }

    return phase_mdeg;
}

s32 dsp_phase_difference_mdeg(
    s32 voltage_phase_mdeg,
    s32 current_phase_mdeg
)
{
    return dsp_wrap_phase_mdeg(
        voltage_phase_mdeg - current_phase_mdeg
    );
}

s32 dsp_channel_skew_mdeg(u32 frequency_hz)
{
    double skew_mdeg;

    skew_mdeg =
        360.0 *
        (double)frequency_hz *
        CHANNEL_SKEW_SECONDS *
        1000.0;

    if (skew_mdeg >= 0.0)
    {
        return (s32)(skew_mdeg + 0.5);
    }

    return (s32)(skew_mdeg - 0.5);
}

s32 dsp_correct_vi_phase_mdeg(
    s32 raw_vi_phase_mdeg,
    u32 frequency_hz
)
{
    return dsp_wrap_phase_mdeg(
        raw_vi_phase_mdeg -
        dsp_channel_skew_mdeg(frequency_hz)
    );
}

void dsp_print_channel(
    const char *name,
    const calibrated_sample_t *result
)
{
    u32 mv_whole;
    u32 mv_frac;
    u32 phase_abs;

    mv_whole = result->vpp_uV / 1000;
    mv_frac = result->vpp_uV % 1000;

    xil_printf(
        "%s Vpp:   %d.%03d mV\r\n",
        name,
        mv_whole,
        mv_frac
    );

    if (result->phase_mdeg < 0)
    {
        phase_abs = (u32)(-result->phase_mdeg);
        xil_printf(
            "%s phase: -%d.%03d deg\r\n",
            name,
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
    else
    {
        phase_abs = (u32)result->phase_mdeg;
        xil_printf(
            "%s phase:  %d.%03d deg\r\n",
            name,
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
}

void dsp_print_phase(
    const char *name,
    s32 phase_mdeg
)
{
    u32 phase_abs;

    if (phase_mdeg < 0)
    {
        phase_abs = (u32)(-phase_mdeg);
        xil_printf(
            "%s: -%d.%03d deg\r\n",
            name,
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
    else
    {
        phase_abs = (u32)phase_mdeg;
        xil_printf(
            "%s:  %d.%03d deg\r\n",
            name,
            phase_abs / 1000,
            phase_abs % 1000
        );
    }
}
