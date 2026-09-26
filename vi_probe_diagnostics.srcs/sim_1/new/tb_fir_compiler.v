`timescale 1ns / 1ps

module tb_fir_compiler;

    reg signed [31:0] s_axis_data_tdata;

    reg s_axis_data_tvalid;
    reg aclk = 0;
    
    wire s_axis_data_tready;
    wire signed [47:0] m_axis_data_tdata;
    wire m_axis_data_tvalid;
    
    eclypse_test_fir_compiler_0_0 dut (.s_axis_data_tdata(s_axis_data_tdata),
                                       .s_axis_data_tvalid(s_axis_data_tvalid),
                                       .s_axis_data_tready(s_axis_data_tready),
                                       .aclk(aclk),
                                       .m_axis_data_tdata(m_axis_data_tdata),
                                       .m_axis_data_tvalid(m_axis_data_tvalid)
                                      );
    
    always #5 aclk = ~aclk;
    
    reg signed [25:0] fir_input_mem [0:3999];   
    reg signed [45:0] fir_expected_output_mem [0:4499];
    
    integer i;
    
    initial begin
    
        // Loads the mixed I inputs and expected I outputs into memory
        $readmemh("expected_i.mem", fir_input_mem);  
        $readmemh("expected_fir_i_46b.mem", fir_expected_output_mem);
        
        s_axis_data_tdata = 32'd0;
        s_axis_data_tvalid = 1'b0;
        
        // Feeds the 4000 sample inputs to the FIR 
        for (i = 0; i < 4000; i = i + 1) begin
            @(negedge aclk);
            s_axis_data_tdata = {{6{fir_input_mem[i][25]}}, fir_input_mem[i]};
            s_axis_data_tvalid = 1'b1;
            
            while(!s_axis_data_tready) 
                @(posedge aclk);
        end
    
    end             
    
    integer out_count = 0;
    integer errors = 0;

    always @(posedge aclk) begin
        if (m_axis_data_tvalid) begin
    
            if (m_axis_data_tdata[45:0] !== fir_expected_output_mem[out_count]) begin
                $display(
                    "ERROR: output=%0d expected=%h got=%h",
                    out_count,
                    fir_expected_output_mem[out_count],
                    m_axis_data_tdata[45:0]
                );
    
                errors = errors + 1;
            end
    
            out_count = out_count + 1;
    
            if (out_count == 4000) begin
                if (errors == 0)
                    $display("PASS: All FIR outputs matched MATLAB.");
                else
                    $display("FAIL: %0d FIR mismatches.", errors);
    
                $finish;
            end
        end
    end                   
        
    initial begin
        #1000000;
        $display("TIMEOUT: FIR testbench did not complete.");
        $finish;
    end  
                                      
                                      
    
endmodule
