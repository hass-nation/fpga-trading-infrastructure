`timescale 1ns/1ps
// Two-entry, non-fallthrough elastic queue. Upstream ready is a function
// only of registered occupancy; downstream ready never reaches it in the
// same cycle. Once full, one pop reopens upstream ready on the next cycle.
module registered_ready_fifo #(parameter integer WIDTH=32)(
 input logic clock,reset_n,
 input logic in_valid,output logic in_ready,input logic [WIDTH-1:0] in_data,
 output logic out_valid,input logic out_ready,output logic [WIDTH-1:0] out_data,
 output logic [1:0] level
);
 logic [WIDTH-1:0] head,tail;
 logic push,pop;
 assign in_ready=level<2;
 assign out_valid=level!=0;
 assign out_data=head; // data is qualified by out_valid
 assign push=in_valid&&in_ready;
 assign pop=out_valid&&out_ready;
 always_ff @(posedge clock or negedge reset_n)begin
  if(!reset_n)level<=0;
  else case({push,pop})
   2'b10:level<=level+1'b1;
   2'b01:level<=level-1'b1;
   default:level<=level;
  endcase
 end
 // No datapath reset: clearing occupancy discards all stale payloads.
 always_ff @(posedge clock)begin
  if(push)begin
   if(level==0||pop)head<=in_data;
   else tail<=in_data;
  end else if(pop&&level==2)head<=tail;
 end
endmodule
