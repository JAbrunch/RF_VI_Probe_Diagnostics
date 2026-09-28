`timescale 1ns / 1ps

module tb_axis_packetizer;

    parameter DATA_WIDTH = 96;
    parameter PACKET_LEN = 16;

    reg clk = 0;
    reg resetn;

    reg  [DATA_WIDTH-1:0] s_axis_tdata;
    reg                   s_axis_tvalid;
    wire                  s_axis_tready;

    wire [DATA_WIDTH-1:0] m_axis_tdata;
    wire                  m_axis_tvalid;
    reg                   m_axis_tready;
    wire                  m_axis_tlast;


    // --------------------------------------------------------------------
    // DUT
    // --------------------------------------------------------------------

    axis_packetizer #(
        .DATA_WIDTH(DATA_WIDTH),
        .PACKET_LEN(PACKET_LEN)
    )
    dut (
        .clk(clk),
        .resetn(resetn),

        .s_axis_tdata(s_axis_tdata),
        .s_axis_tvalid(s_axis_tvalid),
        .s_axis_tready(s_axis_tready),

        .m_axis_tdata(m_axis_tdata),
        .m_axis_tvalid(m_axis_tvalid),
        .m_axis_tready(m_axis_tready),
        .m_axis_tlast(m_axis_tlast)
    );


    // --------------------------------------------------------------------
    // 100 MHz Clock
    // --------------------------------------------------------------------

    always #5 clk = ~clk;


    // --------------------------------------------------------------------
    // Debug Monitor
    //
    // Prints:
    //   - Every successfully accepted AXI beat
    //   - Every valid beat stalled by TREADY = 0
    //
    // dut.counter is referenced only for simulation/debug.
    // --------------------------------------------------------------------

    always @(posedge clk) begin

        if (resetn) begin

            if (s_axis_tvalid && s_axis_tready) begin

                $display(
                    "[TRANSFER] time=%0t  data=%0d  counter=%0d  TLAST=%0b",
                    $time,
                    s_axis_tdata,
                    dut.counter,
                    m_axis_tlast
                );

            end

            else if (s_axis_tvalid && !s_axis_tready) begin

                $display(
                    "[STALL]    time=%0t  data=%0d  counter=%0d  TLAST=%0b",
                    $time,
                    s_axis_tdata,
                    dut.counter,
                    m_axis_tlast
                );

            end

        end

    end


    integer i;


    initial begin

        // ================================================================
        // Initial Conditions
        // ================================================================

        $display("");
        $display("============================================================");
        $display("AXI4-Stream Packetizer Testbench");
        $display("DATA_WIDTH = %0d", DATA_WIDTH);
        $display("PACKET_LEN = %0d", PACKET_LEN);
        $display("============================================================");
        $display("");

        resetn        = 0;
        s_axis_tdata  = 0;
        s_axis_tvalid = 0;
        m_axis_tready = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // TEST 1:
        // Normal Flow
        //
        // TVALID = 1
        // TREADY = 1
        //
        // Expected:
        //   - Every beat transfers
        //   - Counter increments every accepted beat
        //   - TLAST asserted on every 16th accepted beat
        // ================================================================

        $display("");
        $display("============================================================");
        $display("TEST 1: Normal Flow");
        $display("TVALID = 1, TREADY = 1");
        $display("============================================================");

        resetn = 1;

        repeat (2) @(posedge clk);

        m_axis_tready = 1;
        s_axis_tvalid = 1;

        for (i = 0; i < PACKET_LEN + 4; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        @(negedge clk);
        s_axis_tvalid = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // Reset Between Tests
        // ================================================================

        resetn        = 0;
        s_axis_tdata  = 0;
        s_axis_tvalid = 0;
        m_axis_tready = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // TEST 2:
        // No Valid Data
        //
        // TVALID = 0
        // TREADY = 1
        //
        // Expected:
        //   - No transfers occur
        //   - Counter remains at zero
        //   - TLAST remains low
        // ================================================================

        $display("");
        $display("============================================================");
        $display("TEST 2: No Valid Data");
        $display("TVALID = 0, TREADY = 1");
        $display("============================================================");

        resetn = 1;

        repeat (2) @(posedge clk);

        m_axis_tready = 1;
        s_axis_tvalid = 0;

        for (i = 0; i < PACKET_LEN + 4; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        repeat (3) @(posedge clk);


        // ================================================================
        // Reset Between Tests
        // ================================================================

        resetn        = 0;
        s_axis_tdata  = 0;
        s_axis_tvalid = 0;
        m_axis_tready = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // TEST 3:
        // Downstream Never Ready
        //
        // TVALID = 1
        // TREADY = 0
        //
        // Expected:
        //   - No transfers occur
        //   - Counter remains at zero
        //   - Upstream is stalled
        // ================================================================

        $display("");
        $display("============================================================");
        $display("TEST 3: Downstream Never Ready");
        $display("TVALID = 1, TREADY = 0");
        $display("============================================================");

        resetn = 1;

        repeat (2) @(posedge clk);

        m_axis_tready = 0;
        s_axis_tvalid = 1;

        for (i = 0; i < PACKET_LEN + 4; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        @(negedge clk);
        s_axis_tvalid = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // Reset Between Tests
        // ================================================================

        resetn        = 0;
        s_axis_tdata  = 0;
        s_axis_tvalid = 0;
        m_axis_tready = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // TEST 4:
        // TVALID Gap Mid-Packet
        //
        // Expected:
        //   - First 8 beats transfer normally
        //   - Counter pauses while TVALID = 0
        //   - Counter resumes where it left off
        //   - TLAST still occurs on the 16th accepted beat
        // ================================================================

        $display("");
        $display("============================================================");
        $display("TEST 4: TVALID Gap Mid-Packet");
        $display("============================================================");

        resetn = 1;

        repeat (2) @(posedge clk);

        m_axis_tready = 1;
        s_axis_tvalid = 1;

        // Transfer first 8 beats: data 0-7
        for (i = 0; i < 8; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        // Pause upstream
        @(negedge clk);
        s_axis_tvalid = 0;

        $display("--- TVALID LOW: counter should hold ---");

        repeat (4) @(posedge clk);

        // Resume with data 8
        @(negedge clk);
        s_axis_tdata  = 8;
        s_axis_tvalid = 1;

        $display("--- TVALID HIGH: transfers resume ---");

        for (i = 9; i < PACKET_LEN + 4; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        @(negedge clk);
        s_axis_tvalid = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // Reset Between Tests
        // ================================================================

        resetn        = 0;
        s_axis_tdata  = 0;
        s_axis_tvalid = 0;
        m_axis_tready = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // TEST 5:
        // TREADY Stall Mid-Packet
        //
        // Expected:
        //   - First 8 beats transfer normally
        //   - Counter pauses while TREADY = 0
        //   - Current valid TDATA remains unchanged
        //   - Counter resumes when TREADY returns
        //   - TLAST still occurs on the 16th accepted beat
        // ================================================================

        $display("");
        $display("============================================================");
        $display("TEST 5: TREADY Stall Mid-Packet");
        $display("============================================================");

        resetn = 1;

        repeat (2) @(posedge clk);

        m_axis_tready = 1;
        s_axis_tvalid = 1;

        // Transfer first 8 beats: data 0-7
        for (i = 0; i < 8; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        // Present beat 9 but stall downstream
        @(negedge clk);
        s_axis_tdata  = 8;
        m_axis_tready = 0;

        $display("--- TREADY LOW: data=8 should remain stalled ---");

        // Hold same beat for several clocks
        repeat (4) @(posedge clk);

        // Resume downstream
        @(negedge clk);
        m_axis_tready = 1;

        $display("--- TREADY HIGH: stalled beat should transfer ---");

        for (i = 9; i < PACKET_LEN + 4; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        @(negedge clk);
        s_axis_tvalid = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // Reset Between Tests
        // ================================================================

        resetn        = 0;
        s_axis_tdata  = 0;
        s_axis_tvalid = 0;
        m_axis_tready = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // TEST 6:
        // Stall Final / TLAST Beat
        //
        // Expected:
        //   - First 15 beats transfer normally
        //   - Counter reaches 15
        //   - Final beat is presented with TLAST = 1
        //   - TREADY goes low before final beat is accepted
        //   - Counter remains at 15 during stall
        //   - TDATA remains 15
        //   - TLAST remains 1
        //   - When TREADY returns, final beat transfers
        //   - Counter wraps to zero
        // ================================================================

        $display("");
        $display("============================================================");
        $display("TEST 6: Stall Final TLAST Beat");
        $display("============================================================");

        resetn = 1;

        repeat (2) @(posedge clk);

        m_axis_tready = 1;
        s_axis_tvalid = 1;

        // Transfer first 15 beats: data 0-14
        for (i = 0; i < PACKET_LEN - 1; i = i + 1) begin
            @(negedge clk);
            s_axis_tdata = i;
        end

        // Present final beat but prevent transfer
        @(negedge clk);
        s_axis_tdata  = PACKET_LEN - 1;
        m_axis_tready = 0;

        $display("");
        $display("--- FINAL BEAT STALLED ---");
        $display("Expected during stall:");
        $display("data=%0d, counter=%0d, TLAST=1",
                 PACKET_LEN - 1,
                 PACKET_LEN - 1);

        repeat (4) @(posedge clk);

        // Accept final beat
        @(negedge clk);
        m_axis_tready = 1;

        $display("--- TREADY HIGH: final TLAST beat should transfer ---");

        @(posedge clk);

        @(negedge clk);
        s_axis_tvalid = 0;

        repeat (3) @(posedge clk);


        // ================================================================
        // End Simulation
        // ================================================================

        $display("");
        $display("============================================================");
        $display("ALL PACKETIZER TESTS COMPLETE");
        $display("============================================================");
        $display("");

        $finish;

    end

endmodule