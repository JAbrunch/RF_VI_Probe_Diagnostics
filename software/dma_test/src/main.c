#include "app_config.h"
#include "dds_control.h"
#include "dma_capture.h"
#include "dsp_processing.h"
#include "zmod_calibration.h"
#include <ctype.h>
#include <stdlib.h>

#include "xil_printf.h"
#include "xstatus.h"

u32 read_freq_from_terminal(void);

u32 read_freq_from_terminal(){

    char input_buffer[16];

    u32 index = 0;

    char c;
    u32 frequency = 0;

    while (c != '\r' && c != '\n'){

        c = inbyte();
        if (isdigit((unsigned char)c)){
            input_buffer[index] = c;
            index++;
        }
    }

    input_buffer[index] = '\0';    
    frequency = (u32)strtoul(input_buffer, NULL, 10);


    return frequency;
}

int main(void)
{
    int Status;
    const u8 *rx_buffer;

    zmod_factory_cal_t zmod_cal;

    u64 voltage_raw_magnitude;
    s64 voltage_raw_phase;
    u64 current_raw_magnitude;
    s64 current_raw_phase;

    calibrated_sample_t voltage;
    calibrated_sample_t current;

    s32 raw_vi_phase;
    s32 channel_skew;
    s32 corrected_vi_phase;
    
    u32 freq_from_terminal;

    xil_printf("Enter operating frequency: ");

    freq_from_terminal = read_freq_from_terminal();

    xil_printf("\r\n");
    xil_printf("========================================\r\n");
    xil_printf("RF V/I Probe DSP Test\r\n");
    xil_printf("========================================\r\n");

    Status =
        zmod_read_factory_calibration(
            &zmod_cal
        );

    if (Status != XST_SUCCESS)
    {
        xil_printf(
            "WARNING: Factory calibration read failed.\r\n"
        );
        zmod_cal.valid = 0;
    }

    Status = dma_capture_init();
    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    stream_gate_set(0);

    Status =
        dds_set_frequency(
            freq_from_terminal
        );

    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    Status = dma_capture_packet();
    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    rx_buffer = dma_capture_buffer();

    for (u32 record = 0; record < PRINT_RECORDS; record++)
    {
        u32 start = record * RECORD_BYTES;

        dsp_unpack_cordic_record(
            &rx_buffer[start + CURRENT_OFFSET],
            &current_raw_magnitude,
            &current_raw_phase
        );

        dsp_unpack_cordic_record(
            &rx_buffer[start + VOLTAGE_OFFSET],
            &voltage_raw_magnitude,
            &voltage_raw_phase
        );

        dsp_calibrate_sample(
            voltage_raw_magnitude,
            voltage_raw_phase,
            DSP_CHANNEL_VOLTAGE,
            &zmod_cal,
            &voltage
        );

        dsp_calibrate_sample(
            current_raw_magnitude,
            current_raw_phase,
            DSP_CHANNEL_CURRENT,
            &zmod_cal,
            &current
        );

        raw_vi_phase =
            dsp_phase_difference_mdeg(
                voltage.phase_mdeg,
                current.phase_mdeg
            );

        channel_skew =
            dsp_channel_skew_mdeg(
                DDS_TEST_FREQ_HZ
            );

        corrected_vi_phase =
            dsp_correct_vi_phase_mdeg(
                raw_vi_phase,
                DDS_TEST_FREQ_HZ
            );

        xil_printf("\r\nRecord %d\r\n", record);
        xil_printf("----------------------------------------\r\n");

        dsp_print_channel("Voltage", &voltage);
        dsp_print_channel("Current", &current);

        dsp_print_phase("Raw V-I phase", raw_vi_phase);
        dsp_print_phase("Estimated channel skew", channel_skew);
        dsp_print_phase("Corrected V-I phase", corrected_vi_phase);
    }

    xil_printf("\r\nTest complete.\r\n");

    while (1)
    {
    }

    return XST_SUCCESS;
}
