`timescale 1ns / 1ps

module tb_dds_unpacker;

    reg  [31:0] dds_data;
    reg dds_valid_in;
    wire signed [11:0] sine;
    wire signed [11:0] cosine;
    wire dds_valid;
    
    
    dds_unpacker dut (.dds_data(dds_data), 
                      .dds_valid_in(dds_valid_in),
                      .sine(sine),
                      .cosine(cosine),
                      .dds_valid(dds_valid)
                      );
                        
    initial begin
        
        dds_valid_in = 1'b1;
        
        dds_data = 32'hDEADBEEF;
        #10;
        dds_data = 32'h1234ABCD;
        #10;
        dds_data = 32'hBEEFDEAD;
        #10;
        
        
    
        $finish;
    end
                                                                          
    
    
endmodule
