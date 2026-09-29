`timescale 1ns / 1ps

module tb_fir_compiler;

    reg signed [31:0] s_axis_data_tdata;
    reg s_axis_data_tvalid;
    reg aclk = 0;

    wire s_axis_data_tready;
    wire signed [47:0] m_axis_data_tdata;
    wire m_axis_data_tvalid;

    eclypse_test_fir_compiler_0_0 dut (
        .s_axis_data_tdata  (s_axis_data_tdata),
        .s_axis_data_tvalid (s_axis_data_tvalid),
        .s_axis_data_tready (s_axis_data_tready),
        .aclk               (aclk),
        .m_axis_data_tdata  (m_axis_data_tdata),
        .m_axis_data_tvalid (m_axis_data_tvalid)
    );

    // 100 MHz clock
    always #5 aclk = ~aclk;


    // ---------------------------------------------------------------------
    // Input vectors
    // ---------------------------------------------------------------------

    reg signed [25:0] fir_input_mem [0:3999];

    integer i;


    // ---------------------------------------------------------------------
    // Output capture
    // ---------------------------------------------------------------------

    integer out_count = 0;
    integer output_file;


    // ---------------------------------------------------------------------
    // Stimulus
    // ---------------------------------------------------------------------

    initial begin

        // Load 4000 mixer I samples
        $readmemh("expected_i.mem", fir_input_mem);

        // Open DUT output file
        output_file = $fopen(
            "fir_decim10_dut_output_i_46b.mem",
            "w"
        );

        if (output_file == 0) begin
            $display("ERROR: Could not open output file.");
            $finish;
        end

        s_axis_data_tdata  = 32'd0;
        s_axis_data_tvalid = 1'b0;


        // Feed all 4000 samples into the FIR
        for (i = 0; i < 4000; i = i + 1) begin

            @(negedge aclk);

            // Sign-extend 26-bit mixer sample to FIR's 32-bit AXI input
            s_axis_data_tdata =
                {{6{fir_input_mem[i][25]}}, fir_input_mem[i]};

            s_axis_data_tvalid = 1'b1;

            // Wait until FIR accepts this input sample
            while (!s_axis_data_tready)
                @(posedge aclk);

        end


        // IMPORTANT:
        // Stop presenting samples after input #3999.
        @(negedge aclk);

        s_axis_data_tvalid = 1'b0;
        s_axis_data_tdata  = 32'd0;

    end


    // ---------------------------------------------------------------------
    // Capture decimated FIR outputs
    // ---------------------------------------------------------------------

    always @(posedge aclk) begin

        if (m_axis_data_tvalid) begin

            // Meaningful Full Precision FIR result is bits [45:0].
            //
            // 46 bits requires 12 hexadecimal digits in the .mem file.
            $fdisplay(
                output_file,
                "%012h",
                m_axis_data_tdata[45:0]
            );

            out_count = out_count + 1;

            $display(
                "FIR output %0d: %h",
                out_count - 1,
                m_axis_data_tdata[45:0]
            );


            // 4000 inputs / decimation by 10 = 400 outputs
            if (out_count == 400) begin

                $fclose(output_file);

                $display("");
                $display("PASS: Captured 400 decimated FIR outputs.");
                $display(
                    "Output written to fir_decim10_dut_output_i_46b.mem"
                );

                $finish;

            end
        end

    end


    // ---------------------------------------------------------------------
    // Timeout
    // ---------------------------------------------------------------------

    initial begin

        #1000000;

        $display("");
        $display(
            "TIMEOUT: Testbench captured only %0d / 400 FIR outputs.",
            out_count
        );

        $fclose(output_file);
        $finish;

    end

endmodule