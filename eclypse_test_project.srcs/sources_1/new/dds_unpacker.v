`timescale 1ns / 1ps
//////////////////////////////////////////////////////////////////////////////////
// Project: RF V/I Probe Diagnostics
// Module: dds_unpacker
// Engineer: Joshua Abrantes
// Created: 09/22/2026
//
// Description:
//   Unpacks the DDS Compiler AXI-stream output word into separate
//   signed sine and cosine samples for use by the I/Q mixers.
//
//   Sine:   dds_data[27:16]
//   Cosine: dds_data[11:0]
//
// Notes:
//   DDS output width is 12 bits per waveform.
//   Each waveform is sign-extended into a 16-bit AXI field by the
//   DDS Compiler; only the 12-bit numerical values are exposed here.
//   Intended for operation in the ZmodDcoClkOut / ADC DSP clock domain.
//
// Revision:
//   v1.0 - Initial implementation
//////////////////////////////////////////////////////////////////////////////////

module dds_unpacker(
    input  [31:0] dds_data,
    input dds_valid_in,
    output signed [11:0] sine,
    output signed [11:0] cosine,
    output dds_valid
);

    assign sine = dds_data[27:16];
    assign cosine = dds_data[11:0];
    assign dds_valid = dds_valid_in;
    
endmodule
