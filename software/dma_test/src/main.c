#include "app_config.h"
#include "dds_control.h"
#include "dma_capture.h"
#include "dsp_processing.h"
#include "zmod_calibration.h"

#include <ctype.h>
#include <stdlib.h>

#include "xil_printf.h"
#include "xstatus.h"


#define MIN_OPERATING_FREQ_HZ   4000000U
#define MAX_OPERATING_FREQ_HZ   8000000U

/*
 * 4096 records / 100 kS/s = 40.96 ms per DMA buffer.
 *
 * Printing every 25 completed buffers is approximately
 * once per second and avoids hammering the UART.
 */
#define PRINT_EVERY_N_BUFFERS   25U


char inbyte(void);

u32 read_freq_from_terminal(void);


u32 read_freq_from_terminal(void)
{
    char input_buffer[16];

    u32 index = 0;
    u32 frequency;

    while (1)
    {
        char c = inbyte();

        if (c == '\r' || c == '\n')
        {
            break;
        }

        if (
            isdigit((unsigned char)c) &&
            index < (sizeof(input_buffer) - 1)
        )
        {
            input_buffer[index] = c;
            index++;
        }
    }

    input_buffer[index] = '\0';

    frequency =
        (u32)strtoul(
            input_buffer,
            NULL,
            10
        );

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
    u32 completed_buffer_count = 0;


    xil_printf(
        "\r\n========================================\r\n"
    );
    xil_printf(
        "RF V/I Probe DSP Test\r\n"
    );
    xil_printf(
        "========================================\r\n"
    );


    /*
     * Get operating frequency before starting continuous
     * acquisition.
     */
    while (1)
    {
        xil_printf(
            "Enter operating frequency (4000000 - 8000000 Hz): "
        );

        freq_from_terminal =
            read_freq_from_terminal();

        xil_printf("\r\n");

        if (
            freq_from_terminal >= MIN_OPERATING_FREQ_HZ &&
            freq_from_terminal <= MAX_OPERATING_FREQ_HZ
        )
        {
            break;
        }

        xil_printf(
            "Invalid frequency. Enter a value from 4 MHz to 8 MHz.\r\n"
        );
    }


    /*
     * Read Zmod factory calibration.
     */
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


    /*
     * Initialize DMA subsystem.
     *
     * dma_capture_init() establishes:
     *
     *     active_dma_buffer        -> RxBufferA
     *     latest_completed_buffer  -> NULL
     */

    xil_printf("Before DMA init\r\n");

    Status =
        dma_capture_init();

    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    xil_printf("After DMA init\r\n");


    /*
     * Program shared DDS/NCO using runtime frequency.
     */
    Status =
        dds_set_frequency(
            freq_from_terminal
        );

    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }

    xil_printf("After DDS set\r\n");


    xil_printf(
        "Operating frequency: %d Hz\r\n",
        freq_from_terminal
    );


    /*
     * Arm the first DMA transaction.
     *
     * dma_capture_start() starts DMA into RxBufferA
     * and returns immediately.
     */
    Status =
        dma_capture_start();

    if (Status != XST_SUCCESS)
    {
        return XST_FAILURE;
    }


    /*
     * Continuous acquisition loop.
     */
    while (1)
    {
        /*
         * Wait for the currently active DMA buffer to finish.
         *
         * dma_capture_service():
         *
         *     waits for current DMA
         *     marks current buffer completed
         *     invalidates completed buffer
         *     switches A <-> B
         *     immediately arms next DMA
         *     returns
         *
         * Therefore, when this function returns, the opposite
         * buffer should already be filling.
         */
        Status =
            dma_capture_service();

        if (Status != XST_SUCCESS)
        {
            xil_printf(
                "ERROR: DMA service failed.\r\n"
            );

            return XST_FAILURE;
        }


        /*
         * Get the buffer DMA just finished writing.
         */
        rx_buffer =
            dma_capture_buffer();

        /*
         * This should only be NULL before the first DMA
         * completion, but keep the check for safety.
         */
        if (rx_buffer == NULL)
        {
            continue;
        }


        completed_buffer_count++;


        /*
         * Don't continuously dump records over UART.
         *
         * At the current 4096-record buffer length, DMA
         * completes about 24 times per second.
         */
        if (
            completed_buffer_count <
            PRINT_EVERY_N_BUFFERS
        )
        {
            continue;
        }

        completed_buffer_count = 0;


        xil_printf(
            "\r\n========================================\r\n"
        );

        xil_printf(
            "Latest completed DMA buffer\r\n"
        );

        xil_printf(
            "========================================\r\n"
        );


        /*
         * Process a few records from the completed buffer.
         *
         * The opposite DMA buffer is already filling while
         * this code executes.
         */
        for (
            u32 record = 0;
            record < PRINT_RECORDS;
            record++
        )
        {
            u32 start =
                record * RECORD_BYTES;


            dsp_unpack_cordic_record(
                &rx_buffer[
                    start +
                    CURRENT_OFFSET
                ],
                &current_raw_magnitude,
                &current_raw_phase
            );


            dsp_unpack_cordic_record(
                &rx_buffer[
                    start +
                    VOLTAGE_OFFSET
                ],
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


            /*
             * IMPORTANT:
             * use the actual runtime DDS frequency here,
             * not DDS_TEST_FREQ_HZ.
             */
            channel_skew =
                dsp_channel_skew_mdeg(
                    freq_from_terminal
                );


            corrected_vi_phase =
                dsp_correct_vi_phase_mdeg(
                    raw_vi_phase,
                    freq_from_terminal
                );


            xil_printf(
                "\r\nRecord %d\r\n",
                record
            );

            xil_printf(
                "----------------------------------------\r\n"
            );


            dsp_print_channel(
                "Voltage",
                &voltage
            );


            dsp_print_channel(
                "Current",
                &current
            );


            dsp_print_phase(
                "Raw V-I phase",
                raw_vi_phase
            );


            dsp_print_phase(
                "Estimated channel skew",
                channel_skew
            );


            dsp_print_phase(
                "Corrected V-I phase",
                corrected_vi_phase
            );
        }
    }


    return XST_SUCCESS;
}