`timescale 1ns / 1ps
//////////////////////////////////////////////////////////////////////////////////
// Project: RF V/I Probe Diagnostics
// Module: channel_unpacker
// Engineer: Joshua Abrantes
// Created: 09/22/2026
//
// Description:
//   Unpacks the 32-bit Zmod Digitizer AXI-stream data word into two
//   signed 14-bit ADC channel samples.
//
//   Channel 1: TDATA[31:18]
//   Channel 2: TDATA[15:2]
//
// Notes:
//   Input samples are two's-complement encoded.
//   Intended for operation in the ZmodDcoClkOut domain.
//
// Revision:
//   v1.0 - Initial implementation
//////////////////////////////////////////////////////////////////////////////////

module channel_unpacker(
    input        TVALID,
    input  [31:0] channel_data,
    output        sample_valid,
    output signed [13:0] voltage_channel,
    output signed [13:0] current_channel
);

    assign voltage_channel = channel_data[31:18];
    assign current_channel = channel_data[15:2];
    assign sample_valid     = TVALID;

endmodule
