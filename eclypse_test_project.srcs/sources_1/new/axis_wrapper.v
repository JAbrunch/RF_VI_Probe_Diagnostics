`timescale 1ns / 1ps

module axis_wrapper (

    (* X_INTERFACE_INFO = "xilinx.com:signal:clock:1.0 axis_clk CLK" *)
    (* X_INTERFACE_PARAMETER = "XIL_INTERFACENAME axis_clk, ASSOCIATED_BUSIF m_axis, FREQ_HZ 100000000" *)
    input wire axis_clk,

    input wire signed [25:0] data_in,
    input wire               valid_in,

    input wire               m_axis_tready,

    (* X_INTERFACE_INFO = "xilinx.com:interface:axis:1.0 m_axis TDATA" *)
    output wire [31:0]       m_axis_tdata,

    (* X_INTERFACE_INFO = "xilinx.com:interface:axis:1.0 m_axis TVALID" *)
    output wire              m_axis_tvalid
);

    assign m_axis_tdata  = {{6{data_in[25]}}, data_in};
    assign m_axis_tvalid = valid_in;

endmodule