`timescale 1ns / 1ps
//////////////////////////////////////////////////////////////////////////////////
// Company: 
// Engineer: 
// 
// Create Date: 09/24/2026 07:45:29 PM
// Design Name: 
// Module Name: tb_mixer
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


module tb_iq_mixer;

    reg  signed [13:0] adc_sample;
    reg signed [11:0] sine;
    reg  signed [11:0] cosine;

    reg adc_valid;
    reg dds_valid;

    wire signed [25:0] i_mixed;
    wire signed [25:0] q_mixed;
    wire mixer_valid;
    
    iq_mixer dut (.adc_sample(adc_sample), 
                  .sine(sine),
                  .cosine(cosine),
                  .adc_valid(adc_valid),
                  .dds_valid(dds_valid),
                  .i_mixed(i_mixed),
                  .q_mixed(q_mixed),
                  .mixer_valid(mixer_valid)
                  );

    reg signed [13:0] adc_input [0:3999];  
    reg signed [11:0] dds_cosine [0:3999];  
    reg signed [11:0] dds_sine [0:3999];  
    reg signed [25:0] expected_i [0:3999];  
    reg signed [25:0] expected_q [0:3999];  
        
    integer i;
    integer errors = 0;
          
    initial begin
    
        adc_valid = 1; dds_valid = 1;
        
        $readmemh("adc_input.mem", adc_input);
        $readmemh("dds_cosine.mem", dds_cosine);
        $readmemh("dds_sine.mem", dds_sine);
        $readmemh("expected_i.mem", expected_i);
        $readmemh("expected_q.mem", expected_q);
        
        #10;
        for (i = 0; i < 4000; i = i + 1) begin
            adc_sample = adc_input[i];
            cosine = dds_cosine[i];
            sine = dds_sine[i];
            #1;
            
            if (i_mixed !== expected_i[i]) begin
                $display("ERROR I: sample=%0d time =%0t expected=%0d got =%0d", 
                        i, $time, expected_i[i], i_mixed
                );
                errors = errors + 1;
            end
            
            if (q_mixed !== expected_q[i]) begin
                $display("ERROR Q: sample=%0d time =%0t expected=%0d got =%0d", 
                        i, $time, expected_q[i], q_mixed
                );
                errors = errors + 1;
            end
        
        end
        
        if (errors == 0)    
            $display("PASS: All 4000 mixer samples matched MATLAB.");
        else 
            $display("FAIL: %0d mismatches detected.", errors);
                
    
        $finish;
    end
                     
                  
                  
                                
endmodule
