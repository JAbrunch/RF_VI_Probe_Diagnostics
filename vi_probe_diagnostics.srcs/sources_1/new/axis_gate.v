module axis_gate #(
    parameter DATA_WIDTH = 96
)(
    input  wire                  stream_enable,
    input  wire                  aclk,
    // Slave side
    input  wire [DATA_WIDTH-1:0] s_axis_tdata,
    input  wire                  s_axis_tvalid,
    input  wire                  s_axis_tlast,
    output wire                  s_axis_tready,

    // Master side
    output wire [DATA_WIDTH-1:0] m_axis_tdata,
    output wire                  m_axis_tvalid,
    output wire                  m_axis_tlast,
    input  wire                  m_axis_tready
);

    assign m_axis_tdata  = s_axis_tdata;
    assign m_axis_tlast  = s_axis_tlast;

    assign m_axis_tvalid = s_axis_tvalid && stream_enable;
    assign s_axis_tready = m_axis_tready && stream_enable;

endmodule