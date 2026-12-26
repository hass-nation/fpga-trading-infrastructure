`timescale 1ns/1ps
// Registered-occupancy synchronous FIFO. DEPTH >= 2, including non-powers
// of two. A full queue may pop and push in the same clock; no fallthrough.
module stream_fifo #(
 parameter integer WIDTH=98,DEPTH=4
)(
 input logic clock,reset_n,
 input logic in_valid,output logic in_ready,input logic [WIDTH-1:0] in_data,
 output logic out_valid,input logic out_ready,output logic [WIDTH-1:0] out_data,
 output logic [$clog2(DEPTH+1)-1:0] level
);
 localparam integer PTR_W=$clog2(DEPTH);
 localparam integer LEVEL_W=$clog2(DEPTH+1);
 localparam logic [PTR_W-1:0] LAST_PTR=DEPTH-1;
 localparam logic [LEVEL_W-1:0] CAPACITY=DEPTH;
 logic [WIDTH-1:0] mem[0:DEPTH-1];
 logic [PTR_W-1:0] wr,rd;
 logic push,pop;
 assign out_valid=level!=0;
 assign out_data=mem[rd];
 assign in_ready=level!=CAPACITY||(out_valid&&out_ready);
 assign push=in_valid&&in_ready;
 assign pop=out_valid&&out_ready;
 always_ff @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin wr<=0;rd<=0;level<=0;end
  else begin
   if(push)begin mem[wr]<=in_data;wr<=wr==LAST_PTR?0:wr+1'b1;end
   if(pop)rd<=rd==LAST_PTR?0:rd+1'b1;
   case({push,pop})
    2'b10:level<=level+1'b1;
    2'b01:level<=level-1'b1;
    default:level<=level;
   endcase
  end
 end
endmodule
