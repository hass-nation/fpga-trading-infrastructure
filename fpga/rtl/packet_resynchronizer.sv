`timescale 1ns/1ps
// Start-of-packet (SOP) is authoritative for alignment. A new SOP before
// TLAST injects one deliberately invalid terminating beat, holding SOP
// unconsumed until the previous packet is closed. Orphan beats are dropped.
// Batch termination cannot be inferred from SOP and is never invented.
module packet_resynchronizer(
 input logic clock,reset_n,
 input logic in_valid,output logic in_ready,input logic [63:0] in_data,
 input logic [7:0] in_keep,input logic in_sop,in_last,in_batch_last,
 output logic out_valid,input logic out_ready,output logic [63:0] out_data,
 output logic [7:0] out_keep,output logic out_last,out_batch_last,
 output logic [63:0] orphan_words,recovered_packets
);
 logic packet_open,repair,orphan;
 assign repair=packet_open&&in_sop;
 assign orphan=!packet_open&&!in_sop;
 assign out_valid=reset_n&&in_valid&&!orphan;
 assign in_ready=reset_n&&(orphan||(!repair&&out_ready));
 assign out_data=repair?64'b0:in_data;
 assign out_keep=repair?8'b0:in_keep;
 assign out_last=repair||in_last;
 assign out_batch_last=!repair&&in_batch_last;
 always_ff @(posedge clock or negedge reset_n) begin
  if(!reset_n)begin packet_open<=0;orphan_words<=0;recovered_packets<=0;end
  else begin
   if(in_valid&&in_ready&&orphan)orphan_words<=orphan_words+1;
   if(out_valid&&out_ready)begin
    packet_open<=!out_last;
    if(repair)recovered_packets<=recovered_packets+1;
   end
  end
 end
endmodule
