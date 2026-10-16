`timescale 1ns / 1ps
// -----------------------------------------------------------------------------
// AXI4-Stream Packetizer
//
// Description:
//   Passes AXI4-Stream data directly from the upstream source to the
//   downstream interface while generating TLAST every PACKET_LEN accepted
//   transfers.
//
//   A transfer occurs only when both TVALID and TREADY are asserted.
//
//   The internal counter tracks the number of accepted beats in the current
//   packet. On the final beat of the packet, TLAST is asserted. The counter
//   resets to zero only after that final beat is successfully transferred.
//
//   This module does not buffer stream data. Downstream backpressure is
//   propagated directly to the upstream source through TREADY.
//
// Default configuration:
//   DATA_WIDTH = 96 bits
//   PACKET_LEN = 16 beats
//
// AXI4-Stream behavior:
//   - TDATA passes through unchanged
//   - TVALID passes through unchanged
//   - TREADY propagates upstream
//   - Counter advances only on TVALID && TREADY
//   - TLAST is asserted on the final valid beat of each packet
//
// Intended datapath:
//   CORDIC -> AXI Packetizer -> AXI4-Stream Data FIFO -> AXI DMA
// -----------------------------------------------------------------------------

module axis_packetizer #(
    parameter DATA_WIDTH  = 96,
    parameter PACKET_LEN  = 4096
)(
    input  wire                  clk,
    input  wire                  resetn,

    input  wire [DATA_WIDTH-1:0] s_axis_v_tdata,
    input  wire                  s_axis_v_tvalid,
    output wire                  s_axis_v_tready,

    input  wire [DATA_WIDTH-1:0] s_axis_i_tdata,
    input  wire                  s_axis_i_tvalid,
    output wire                  s_axis_i_tready,
    
    output wire [DATA_WIDTH*2-1:0] m_axis_tdata,
    output wire                  m_axis_tvalid,
    input  wire                  m_axis_tready,
    output wire                  m_axis_tlast
);

    reg [$clog2(PACKET_LEN)-1:0] counter;        
    
    always @(posedge clk) begin
        if (!resetn) counter <= 0;
        
        else begin
            if (s_axis_v_tvalid && s_axis_v_tready && s_axis_i_tvalid && s_axis_i_tready) begin
                if (counter == PACKET_LEN - 1) 
                    counter <= 0;
                else 
                    counter <= counter + 1;
            end
        end
    end
    
    assign m_axis_tdata = {s_axis_v_tdata, s_axis_i_tdata};
    assign m_axis_tvalid = s_axis_v_tvalid && s_axis_i_tvalid;
    assign s_axis_v_tready = m_axis_tready && s_axis_i_tvalid;
    assign s_axis_i_tready = m_axis_tready && s_axis_v_tvalid;
    assign m_axis_tlast = (counter == (PACKET_LEN-1) && s_axis_v_tvalid == 1'd1 && s_axis_i_tvalid == 1'd1) ? 1 : 0;

endmodule
