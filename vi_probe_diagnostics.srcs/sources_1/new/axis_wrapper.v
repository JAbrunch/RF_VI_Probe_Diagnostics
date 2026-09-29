`timescale 1ns / 1ps

module axis_wrapper (

    (* X_INTERFACE_INFO = "xilinx.com:signal:clock:1.0 axis_clk CLK" *)
    (* X_INTERFACE_PARAMETER = "XIL_INTERFACENAME axis_clk, ASSOCIATED_BUSIF m_axis, FREQ_HZ 100000000" *)
    input wire axis_clk,

    // Synchronized I/Q mixer outputs
    input wire signed [25:0] i_data_in,
    input wire signed [25:0] q_data_in,
    input wire               valid_in,

    // FIR backpressure
    input wire               m_axis_tready,

    // Two 32-bit AXIS lanes packed into one 64-bit TDATA bus
    (* X_INTERFACE_INFO = "xilinx.com:interface:axis:1.0 m_axis TDATA" *)
    output wire [63:0]        m_axis_tdata,

    (* X_INTERFACE_INFO = "xilinx.com:interface:axis:1.0 m_axis TVALID" *)
    output wire               m_axis_tvalid
);

    // Path 0: I
    assign m_axis_tdata[31:0] =
        {{6{i_data_in[25]}}, i_data_in};

    // Path 1: Q
    assign m_axis_tdata[63:32] =
        {{6{q_data_in[25]}}, q_data_in};

    assign m_axis_tvalid = valid_in;

endmodule