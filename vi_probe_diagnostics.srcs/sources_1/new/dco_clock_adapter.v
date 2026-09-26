`timescale 1ns / 1ps

module dco_clock_adapter (
    input  wire dco_in,

    (* X_INTERFACE_INFO = "xilinx.com:signal:clock:1.0 dco_clk CLK" *)
    (* X_INTERFACE_PARAMETER = "XIL_INTERFACENAME dco_clk, FREQ_HZ 100000000, PHASE 0.0" *)
    output wire dco_clk
);

    assign dco_clk = dco_in;

endmodule