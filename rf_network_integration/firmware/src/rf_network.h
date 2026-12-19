#ifndef RF_NETWORK_H
#define RF_NETWORK_H
#include "xil_types.h"
int rf_network_init(void);
void rf_network_poll(void);
int rf_data_connected(void);
int rf_data_was_lost(void);
int rf_send_block(const u8 *header, const u8 *payload, u32 length);
int rf_control_take(char *line, u32 capacity);
int rf_control_reply(const char *line);
#endif
