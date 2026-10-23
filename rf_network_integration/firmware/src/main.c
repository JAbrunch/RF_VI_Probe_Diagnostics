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

static u32 frequency_hz = 6500000, run_id, incomplete, gain_v = 1000000000,
           gain_i = 1000000000, calibration_valid, settling_blocks;
static u8 header[64];
static int frame_active;
static capture_block_t block;
static void put32(u8 *p, u32 n) {
    p[0] = n; p[1] = n >> 8; p[2] = n >> 16; p[3] = n >> 24;
}
static void put64(u8 *p, u64 n) { put32(p, (u32)n); put32(p + 4, (u32)(n >> 32)); }
static void make_header(void) {
    memset(header, 0, sizeof(header));
    memcpy(header, "RVI1", 4); header[4] = 1; header[6] = 1;
    put32(header + 8, RX_LENGTH); put32(header + 12, run_id);
    put64(header + 16, block.sequence); put64(header + 24, block.first_record);
    put32(header + 32, frequency_hz);
    put32(header + 36, RX_LENGTH / RECORD_BYTES);
    put32(header + 40, (calibration_valid ? 1U : 0U) |
          (settling_blocks ? 2U : 0U) | (capture_fault() ? 4U : 0U));
    put32(header + 44, capture_fault());
    put32(header + 48, gain_v); put32(header + 52, gain_i);
    put32(header + 56, 100000); /* nominal processed records/s, not measured */
}
static void handle_command(const char *line) {
    char response[640];
    unsigned long request_id = 0;
    char command[32] = {0}, argument[32] = {0}, extra;
    int fields = sscanf(line, "%lu %31s %31s %c", &request_id,
                        command, argument, &extra);
    const char *error = NULL;
    if (fields < 2 || fields > 3) error = "invalid_command";
    else if (!strcmp(command, "STATUS") && fields == 2) { /* response below */ }
    else if (!strcmp(command, "STOP") && fields == 2) capture_request_stop();
    else if (!strcmp(command, "START") && fields == 2) {
        if (!rf_data_connected()) error = "connect_data_receiver_first";
        else if (capture_running() || capture_queued() || frame_active)
            error = "busy_or_draining";
        else if (capture_fault() || incomplete) error = "restart_application_after_fault";
        else {
            run_id++; settling_blocks = 4;
            /* Enable stream before arming: matches live-flow behavior of the
             * uploaded application. Hardware acceptance must verify framing. */
            stream_gate_set(1);
            if (capture_start() != XST_SUCCESS) error = "capture_start_failed";
        }
    } else if (!strcmp(command, "SET_FREQUENCY") && fields == 3) {
        char *end;
        unsigned long f = strtoul(argument, &end, 10);
        if (!*argument || *end || argument[0] == '-' || f < 4000000 || f > 8000000)
            error = "frequency_out_of_range";
        else if (capture_running() || capture_queued() || frame_active)
            error = "stop_and_drain_first";
        else if (dds_set_frequency((u32)f) != XST_SUCCESS) error = "gpio_readback_failed";
        else frequency_hz = (u32)f;
    } else error = "unknown_command_or_arguments";
    snprintf(response, sizeof(response),
        "{\"id\":%lu,\"ok\":%s,\"error\":\"%s\",\"running\":%s,"
        "\"queued_blocks\":%lu,\"completed_blocks\":%lu,\"run_id\":%lu,"
        "\"configured_frequency_hz\":%lu,\"fault\":%lu,\"incomplete\":%s,"
        "\"data_connected\":%s,\"calibration_valid\":%s}",
        (unsigned long)request_id, error ? "false" : "true", error ? error : "",
        capture_running() ? "true" : "false", (unsigned long)capture_queued(),
        (unsigned long)capture_completed(), (unsigned long)run_id,
        (unsigned long)frequency_hz, (unsigned long)capture_fault(),
        incomplete ? "true" : "false", rf_data_connected() ? "true" : "false",
        calibration_valid ? "true" : "false");
    rf_control_reply(response);
}
int main(void) {
    zmod_factory_cal_t cal;
    char command[128];
    stream_gate_set(1); /* keep DSP stream flowing; no PL redesign in this package */
    if (rf_network_init()) { xil_printf("Network init failed\r\n"); return 1; }
    if (capture_init() != XST_SUCCESS) { xil_printf("DMA init failed\r\n"); return 1; }
    calibration_valid = zmod_read_factory_calibration(&cal) == XST_SUCCESS && cal.valid;
    if (calibration_valid) {
        gain_v = (u32)(ZMOD_THEORETICAL_RANGE * (1.0 + cal.ch1_cg) * 1e9 + 0.5);
        gain_i = (u32)(ZMOD_THEORETICAL_RANGE * (1.0 + cal.ch2_cg) * 1e9 + 0.5);
    }
    if (dds_set_frequency(frequency_hz) != XST_SUCCESS) return 1;
    xil_printf("RF TCP: board 192.168.1.10 control 7000 data 7001; STOPPED\r\n");
    while (1) {
        rf_network_poll();
        if (rf_data_was_lost()) { incomplete = 1; capture_request_stop(); }
        if (rf_control_take(command, sizeof(command))) handle_command(command);
        if (capture_fault()) incomplete = 1;
        if (incomplete && !capture_running() && !rf_data_connected()) {
            frame_active = 0; capture_discard();
        }
        if (!frame_active && rf_data_connected() && capture_peek(&block)) {
            make_header(); frame_active = 1;
        }
        if (frame_active && rf_send_block(header, block.data, RX_LENGTH)) {
            capture_release(); frame_active = 0;
            if (settling_blocks) settling_blocks--;
        }
    }
}
