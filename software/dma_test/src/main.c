#include "app_config.h"
#include "dds_control.h"
#include "dma_capture.h"
#include "dsp_processing.h"
#include "zmod_calibration.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "xil_printf.h"
#include "xstatus.h"
#include "xparameters.h"
#include "xuartps_hw.h"


#define MIN_OPERATING_FREQ_HZ   4000000U
#define MAX_OPERATING_FREQ_HZ   8000000U


/*
 * 4096 records / 100 kS/s = 40.96 ms per DMA buffer.
 *
 * Printing every 25 observed completed buffers avoids
 * hammering the UART.
 */
#define PRINT_EVERY_N_BUFFERS   25U


char inbyte(void);

u32 read_freq_from_terminal(void);



u32 read_freq_from_terminal(void)
{
    char input_buffer[16];

    u32 index = 0;
    double frequency_mhz;
    u32 frequency_hz;


    while (1)
    {
        char c =
            inbyte();


        if (
            c == '\r' ||
            c == '\n'
        )
        {
            break;
        }


        if (
            (
                isdigit(
                    (unsigned char)c
                ) ||
                c == '.'
            ) &&
            index <
                (sizeof(input_buffer) - 1)
        )
        {
            input_buffer[index] = c;
            index++;
        }
    }


    input_buffer[index] =
        '\0';


    frequency_mhz =
        strtod(
            input_buffer,
            NULL
        );


    frequency_hz =
        (u32)(
            frequency_mhz *
            1000000.0 +
            0.5
        );


    return frequency_hz;
}



int main(void)
{
    int Status;

    const u8 *rx_buffer;


    /*
     * Slow UART output must not hold ownership of a
     * live DMA ping-pong buffer.
     *
     * Copy only the records we intend to print.
     */
    u8 print_snapshot[
        PRINT_RECORDS *
        RECORD_BYTES
    ];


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
     * Initial operating frequency.
     */
    while (1)
    {
        xil_printf(
            "Enter frequency in MHz: "
        );


        freq_from_terminal =
            read_freq_from_terminal();


        xil_printf(
            "\r\n"
        );


        break;
    }


    /*
     * Read Zmod factory calibration.
     */
    Status =
        zmod_read_factory_calibration(
            &zmod_cal
        );


    if (
        Status != XST_SUCCESS
    )
    {
        xil_printf(
            "WARNING: Factory calibration read failed.\r\n"
        );

        zmod_cal.valid = 0;
    }


    /*
     * Initialize DMA and register its interrupt.
     */
    Status =
        dma_capture_init();


    if (
        Status != XST_SUCCESS
    )
    {
        return XST_FAILURE;
    }


    /*
     * Program initial DDS frequency.
     */
    Status =
        dds_set_frequency(
            freq_from_terminal
        );


    if (
        Status != XST_SUCCESS
    )
    {
        return XST_FAILURE;
    }


    xil_printf(
        "Operating frequency: %d Hz\r\n",
        freq_from_terminal
    );


    /*
     * Start first DMA transfer.
     *
     * Future transfers are automatically re-armed
     * by the DMA completion ISR.
     */
    Status =
        dma_capture_start();


    if (
        Status != XST_SUCCESS
    )
    {
        return XST_FAILURE;
    }


    xil_printf(
        "\r\nContinuous interrupt-driven acquisition started.\r\n"
    );

    xil_printf(
        "Press 's' at any time to stop acquisition.\r\n"
    );


    /*
     * Main application loop.
     *
     * There is no DMA busy-wait here anymore.
     *
     * The ARM is free to:
     *
     * - check UART
     * - process completed buffers
     * - eventually service lwIP/Ethernet
     * - eventually service the web interface
     */
    while (1)
    {
        /*
         * DMA ISR reported a hardware or re-arm error.
         */
        if (
            dma_capture_has_error()
        )
        {
            xil_printf(
                "ERROR: DMA interrupt handler reported a failure.\r\n"
            );


            Status =
                dma_capture_stop();


            if (
                Status != XST_SUCCESS
            )
            {
                xil_printf(
                    "ERROR: DMA recovery/reset failed.\r\n"
                );
            }


            return XST_FAILURE;
        }


        /*
         * Non-blocking check for a completed DMA buffer.
         *
         * NULL simply means the DMA is still filling
         * the current buffer.
         */
        rx_buffer =
            dma_capture_take_buffer();


        if (
            rx_buffer != NULL
        )
        {
            completed_buffer_count++;
        }


        /*
         * Non-blocking UART check.
         *
         * Unlike the old polling DMA design, this now
         * runs continuously instead of only once every
         * ~40.96 ms.
         */
        if (
            XUartPs_IsReceiveData(
                STDIN_BASEADDRESS
            )
        )
        {
            char command =
                XUartPs_RecvByte(
                    STDIN_BASEADDRESS
                );


            /*
             * Stop command.
             */
            if (
                command == 's' ||
                command == 'S'
            )
            {
                xil_printf(
                    "\r\nStopping acquisition...\r\n"
                );


                /*
                 * Tell ISR not to re-arm after the
                 * current transfer, then reset DMA.
                 */
                Status =
                    dma_capture_stop();


                if (
                    Status != XST_SUCCESS
                )
                {
                    xil_printf(
                        "ERROR: DMA stop failed.\r\n"
                    );

                    return XST_FAILURE;
                }


                rx_buffer = NULL;
                completed_buffer_count = 0;


                xil_printf(
                    "Acquisition stopped and DMA reset.\r\n"
                );

                xil_printf(
                    "Current frequency: %d Hz\r\n",
                    freq_from_terminal
                );


                /*
                 * Acquisition is stopped now, so
                 * blocking UART input is safe.
                 */
                while (1)
                {
                    char choice;


                    xil_printf(
                        "\r\n"
                        "[C] Continue current test\r\n"
                        "[N] Start new test / change frequency\r\n"
                        "Selection: "
                    );


                    choice =
                        inbyte();


                    xil_printf(
                        "%c\r\n",
                        choice
                    );


                    /*
                     * Continue at current frequency.
                     */
                    if (
                        choice == 'c' ||
                        choice == 'C'
                    )
                    {
                        xil_printf(
                            "Restarting acquisition at %d Hz...\r\n",
                            freq_from_terminal
                        );


                        Status =
                            dma_capture_start();


                        if (
                            Status != XST_SUCCESS
                        )
                        {
                            xil_printf(
                                "ERROR: DMA restart failed.\r\n"
                            );

                            return XST_FAILURE;
                        }


                        xil_printf(
                            "Continuous acquisition restarted.\r\n"
                        );

                        xil_printf(
                            "Press 's' at any time to stop acquisition.\r\n"
                        );


                        break;
                    }


                    /*
                     * Start a new test at another
                     * operating frequency.
                     */
                    if (
                        choice == 'n' ||
                        choice == 'N'
                    )
                    {
                        u32 new_frequency;


                        /*
                         * Consume Enter/newline left
                         * behind by menu input.
                         */
                        while (
                            XUartPs_IsReceiveData(
                                STDIN_BASEADDRESS
                            )
                        )
                        {
                            char discard =
                                XUartPs_RecvByte(
                                    STDIN_BASEADDRESS
                                );


                            if (
                                discard != '\r' &&
                                discard != '\n'
                            )
                            {
                                break;
                            }
                        }


                        xil_printf(
                            "\r\nEnter new operating frequency in MHz: "
                        );


                        new_frequency =
                            read_freq_from_terminal();


                        xil_printf(
                            "\r\n"
                        );


                        /*
                         * Update DDS while acquisition
                         * is stopped.
                         */
                        Status =
                            dds_set_frequency(
                                new_frequency
                            );


                        if (
                            Status != XST_SUCCESS
                        )
                        {
                            xil_printf(
                                "ERROR: DDS frequency update failed.\r\n"
                            );

                            return XST_FAILURE;
                        }


                        /*
                         * Update frequency used by
                         * phase-skew correction.
                         */
                        freq_from_terminal =
                            new_frequency;


                        xil_printf(
                            "New operating frequency: %d Hz\r\n",
                            freq_from_terminal
                        );


                        /*
                         * Restart interrupt-driven DMA.
                         */
                        Status =
                            dma_capture_start();


                        if (
                            Status != XST_SUCCESS
                        )
                        {
                            xil_printf(
                                "ERROR: DMA restart failed.\r\n"
                            );

                            return XST_FAILURE;
                        }


                        xil_printf(
                            "Continuous acquisition restarted.\r\n"
                        );

                        xil_printf(
                            "Press 's' at any time to stop acquisition.\r\n"
                        );


                        break;
                    }


                    xil_printf(
                        "Invalid selection. Press C or N.\r\n"
                    );
                }


                continue;
            }
        }


        /*
         * No newly completed DMA buffer.
         *
         * Main loops immediately instead of blocking.
         */
        if (
            rx_buffer == NULL
        )
        {
            continue;
        }


        /*
         * Only generate UART diagnostic output
         * periodically.
         */
        if (
            completed_buffer_count <
            PRINT_EVERY_N_BUFFERS
        )
        {
            continue;
        }


        completed_buffer_count = 0;


        /*
         * IMPORTANT:
         *
         * DMA continues running while xil_printf()
         * executes.
         *
         * Therefore copy the small section we want
         * to inspect before beginning slow UART output.
         */
        memcpy(
            print_snapshot,
            rx_buffer,
            sizeof(print_snapshot)
        );


        rx_buffer =
            print_snapshot;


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
         * Process diagnostic records from the
         * stable local snapshot.
         */
        for (
            u32 record = 0;
            record < PRINT_RECORDS;
            record++
        )
        {
            u32 start =
                record *
                RECORD_BYTES;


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