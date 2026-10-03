`timescale 1ns / 1ps
//////////////////////////////////////////////////////////////////////////////////
// Project: RF V/I Probe Diagnostics
// Module: iq_mixer
// Engineer: Joshua Abrantes
// Created: 09/24/2026
//
// Description:
//   Performs quadrature downconversion of a signed ADC sample using
//   signed sine and cosine samples from the DDS.
//
//   I = ADC * cosine
//   Q = -(ADC * sine)
//
// Notes:
//   ADC input: 14-bit signed
//   DDS inputs: 12-bit signed
//   Full-precision mixer outputs: 26-bit signed
//
//   Mixer output is valid only when both the ADC sample and DDS
//   samples are valid.
//
// Revision:
//   v1.0 - Initial implementation
//////////////////////////////////////////////////////////////////////////////////

module iq_mixer(
    input  signed [13:0] adc_sample,
    input  signed [11:0] sine,
    input  signed [11:0] cosine,

    input                adc_valid,
    input                dds_valid,

    output signed [25:0] i_mixed,
    output signed [25:0] q_mixed,
    output               mixer_valid
);

    wire signed [25:0] i_product; 
    wire signed [25:0] q_product; 
    
    assign i_product = adc_sample * cosine;
    assign q_product = adc_sample * sine;
    
    assign i_mixed = i_product;
    assign q_mixed = -q_product;
    assign mixer_valid = (adc_valid && dds_valid);
    
endmodule