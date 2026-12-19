`timescale 1ns / 1ps

module dds_pinc_bridge(
    input clk,
    input [31:0] pinc,
    input resetn,
    output reg [31:0] config_tdata,
    output reg config_tvalid,
    input config_tready
    );
    
    reg [31:0] last_sent_pinc;
    
    always @(posedge clk) begin
        if (!resetn) begin
            config_tdata <= 0;
            config_tvalid <= 0;
            last_sent_pinc <= 0;
        end
        else begin
        
            if (config_tvalid == 0) begin
            
                if (pinc != last_sent_pinc) begin
                    config_tvalid <= 1;
                    config_tdata <= pinc;
                end
            end else begin
                if (config_tready == 1) begin
                    last_sent_pinc <= config_tdata;
                    config_tvalid <= 0;
                end
            end        
        end
    end
        
            
    
endmodule
