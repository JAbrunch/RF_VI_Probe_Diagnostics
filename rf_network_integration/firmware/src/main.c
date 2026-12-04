#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "app_config.h"
#include "capture_ring.h"
#include "dds_control.h"
#include "rf_network.h"
#include "zmod_calibration.h"
#include "xil_printf.h"
#include "xstatus.h"

// Run settings and calibration stored in each transmitted frame
static u32 frequency_hz = 6500000;
static u32 run_id;
static u32 incomplete;
static u32 gain_v = 1000000000;
static u32 gain_i = 1000000000;
static u32 calibration_valid;
static u32 settling_blocks;

// Keep ownership of this DMA block until lwIP has copied the entire frame
static u8 header[64];
static int frame_active;
static capture_block_t block;

// Reduced payload sent over TCP
static u8 tx_buffer[TX_RECORDS_MAX * RECORD_BYTES];
static u32 tx_bytes;
static u32 tx_records;
static u64 tx_first_record;

/*-----------------------------------------------*/

// Frame encoding: little-endian values match host/protocol.py
static void put32(u8 *p, u32 n) {
    p[0] = n;
    p[1] = n >> 8;
    p[2] = n >> 16;
    p[3] = n >> 24;
}

static void put64(u8 *p, u64 n) {
    put32(p, (u32)n);
    put32(p + 4, (u32)(n >> 32));
}

// Keep every twentieth paired voltage/current record
static void decimate_block(void) {
    u32 factor = PS_DECIMATION_FACTOR;
    u32 remainder = (u32)(block.first_record % factor);
    u32 offset = (factor - remainder) % factor;

    tx_records = 0;

    for (u32 i = offset; i < INPUT_RECORDS; i += factor) {
        memcpy(
            tx_buffer + tx_records * RECORD_BYTES,
            block.data + i * RECORD_BYTES,
            RECORD_BYTES
        );

        tx_records++;
    }

    tx_bytes = tx_records * RECORD_BYTES;
    tx_first_record = (block.first_record + offset) / factor;
}

static void make_header(void) {
    memset(header, 0, sizeof(header));
    memcpy(header, "RVI1", 4);
    header[4] = 1;
    header[6] = 1;

    // Payload size, run identity, and position in the recorded stream
    put32(header + 8, tx_bytes);
    put32(header + 12, run_id);
    put64(header + 16, block.sequence);
    put64(header + 24, tx_first_record);
    put32(header + 32, frequency_hz);
    put32(header + 36, tx_records);

    // Preserve calibration, settling, and capture-fault flags on the wire
    put32(header + 40, (calibration_valid ? 1U : 0U) | (settling_blocks ? 2U : 0U) |
                           (capture_fault() ? 4U : 0U));
    put32(header + 44, capture_fault());
    put32(header + 48, gain_v);
    put32(header + 52, gain_i);
    put32(header + 56, 100000U / PS_DECIMATION_FACTOR);
}

/*-----------------------------------------------*/

// Command actions return an error string, or NULL when accepted
static const char *start_capture(void) {
    if (!rf_data_connected()) {
        return "connect_data_receiver_first";
    }
    if (capture_running() || capture_queued() || frame_active) {
        return "busy_or_draining";
    }
    if (capture_fault() || incomplete) {
        return "restart_application_after_fault";
    }

    run_id++;
    settling_blocks = 4;

    // Keep the uploaded live-flow behavior; verify PL framing on hardware
    if (capture_start() != XST_SUCCESS) {
        return "capture_start_failed";
    }
    stream_gate_set(1);
    return NULL;
}

static const char *set_frequency(const char *argument) {
    char *end;
    unsigned long requested_frequency = strtoul(argument, &end, 10);

    // Finish transmitting the old run before changing its frequency metadata
    if (!*argument || *end || argument[0] == '-' || requested_frequency < DDS_MIN_FREQ_HZ ||
        requested_frequency > DDS_MAX_FREQ_HZ) {
        return "frequency_out_of_range";
    }
    if (capture_running() || capture_queued() || frame_active) {
        return "stop_and_drain_first";
    }
    if (dds_set_frequency((u32)requested_frequency) != XST_SUCCESS) {
        return "gpio_readback_failed";
    }

    frequency_hz = (u32)requested_frequency;
    return NULL;
}

// Every command returns the same status fields expected by the host bridge
static void reply_status(unsigned long request_id, const char *error) {
    char response[640];

    snprintf(response, sizeof(response),
             "{\"id\":%lu,\"ok\":%s,\"error\":\"%s\",\"running\":%s,"
             "\"queued_blocks\":%lu,\"completed_blocks\":%lu,\"run_id\":%lu,"
             "\"configured_frequency_hz\":%lu,\"fault\":%lu,\"incomplete\":%s,"
             "\"data_connected\":%s,\"calibration_valid\":%s}",
             (unsigned long)request_id, error ? "false" : "true", error ? error : "",
             capture_running() ? "true" : "false", (unsigned long)capture_queued(),
             (unsigned long)capture_completed(), (unsigned long)run_id, (unsigned long)frequency_hz,
             (unsigned long)capture_fault(), incomplete ? "true" : "false",
             rf_data_connected() ? "true" : "false", calibration_valid ? "true" : "false");
    rf_control_reply(response);
}

static void handle_command(const char *line) {
    unsigned long request_id = 0;
    char command[32] = {0};
    char argument[32] = {0};
    char extra;
    int fields = sscanf(line, "%lu %31s %31s %c", &request_id, command, argument, &extra);
    const char *error = NULL;

    if (fields < 2 || fields > 3) {
        error = "invalid_command";
    } else if (!strcmp(command, "STATUS") && fields == 2) {
        // No action needed; the status reply is built below
    } else if (!strcmp(command, "STOP") && fields == 2) {
        capture_request_stop();
    } else if (!strcmp(command, "START") && fields == 2) {
        error = start_capture();
    } else if (!strcmp(command, "SET_FREQUENCY") && fields == 3) {
        error = set_frequency(argument);
    } else {
        error = "unknown_command_or_arguments";
    }

    reply_status(request_id, error);
}

/*-----------------------------------------------*/

// Initialize the network, DMA, calibration, and configured DDS frequency
static int initialize_system(void) {
    zmod_factory_cal_t cal;

    stream_gate_set(0); // keep the DSP stream flowing, matching the tested design
    if (rf_network_init()) {
        xil_printf("Network init failed\r\n");
        return 1;
    }
    if (capture_init() != XST_SUCCESS) {
        xil_printf("DMA init failed\r\n");
        return 1;
    }

    // Store factory gain factors scaled by 1e9; host/protocol.py applies them
    calibration_valid = zmod_read_factory_calibration(&cal) == XST_SUCCESS && cal.valid;
    if (calibration_valid) {
        gain_v = (u32)(ZMOD_THEORETICAL_RANGE * (1.0 + cal.ch1_cg) * 1e9 + 0.5);
        gain_i = (u32)(ZMOD_THEORETICAL_RANGE * (1.0 + cal.ch2_cg) * 1e9 + 0.5);
    }
    if (dds_set_frequency(frequency_hz) != XST_SUCCESS) {
        return 1;
    }
    return 0;
}

// Finish or discard queued work using the original fault and ownership rules
static void service_capture(void) {
    if (capture_fault()) {
        incomplete = 1;
    }
    if (incomplete && !capture_running() && !rf_data_connected()) {
        frame_active = 0;
        capture_discard();
    }

    // Build the header once, then continue a partial send on later loop passes
    if (!frame_active && rf_data_connected() && capture_peek(&block)) {
        decimate_block();
        make_header();
        frame_active = 1;
    }

    if (frame_active && rf_send_block(header, tx_buffer, tx_bytes)) {
        capture_release();
        frame_active = 0;
        if (settling_blocks) {
            settling_blocks--;
        }
    }
}

/*-----------------------------------------------*/

// main
int main(void) {
    char command[128];

    if (initialize_system()) {
        return 1;
    }
    xil_printf("RF TCP: board 192.168.1.10 control 7000 data 7001; STOPPED\r\n");

    while (1) {
        rf_network_poll();

        if (rf_data_was_lost()) {
            incomplete = 1;
            capture_request_stop();
        }

        if (rf_control_take(command, sizeof(command))) {
            handle_command(command);
        }

        capture_service();
        service_capture();
    }
}
