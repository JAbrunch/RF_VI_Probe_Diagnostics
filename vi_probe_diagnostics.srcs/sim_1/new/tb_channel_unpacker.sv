`timescale 1ns / 1ps
//////////////////////////////////////////////////////////////////////////////////
// Company: 
// Engineer: 
// 
// Create Date: 09/22/2026 09:49:02 PM
// Design Name: 
// Module Name: tb_channel_unpacker
// Project Name: 
// Target Devices: 
// Tool Versions: 
// Description: 
// 
// Dependencies: 
// 
// Revision:
// Revision 0.01 - File Created
// Additional Comments:
// 
//////////////////////////////////////////////////////////////////////////////////


module tb_channel_unpacker;


    logic TVALID;
    logic [31:0] channel_data; 
    logic sample_valid;
    logic signed [13:0] voltage_channel;
    logic signed [13:0] current_channel;
    
    channel_unpacker dut(.TVALID(TVALID), 
                       .channel_data(channel_data), 
                       .sample_valid(sample_valid),
                       .voltage_channel(voltage_channel),
                       .current_channel(current_channel)
                       );
                       
                       
    initial begin
        channel_data = 32'hEAD_BEEF;
        TVALID = 1'd1;
        #10;
        channel_data = 32'h8008_8008;
        #10; 
        channel_data = 32'h1234_ABCD;
        #10
        $finish;
        
    end                       
    
    
endmodule
