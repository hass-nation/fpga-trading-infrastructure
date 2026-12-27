`timescale 1ns/1ps
// Dual-clock ready/valid FIFO. DEPTH must be a power of two >= 2.
// Resets must assert together, deassert synchronized to their own clocks.
// Only Gray pointers cross synchronizers; the payload remains in the
// dual-port storage until ownership is transferred. No cross-domain level.
module async_stream_fifo #(
 parameter integer WIDTH=75, DEPTH=8
)(
 input logic wr_clock,wr_reset_n,
 input logic in_valid,output logic in_ready,input logic [WIDTH-1:0] in_data,
 input logic rd_clock,rd_reset_n,
 output logic out_valid,input logic out_ready,output logic [WIDTH-1:0] out_data
);
 localparam integer A=$clog2(DEPTH), P=A+1;
 localparam logic [P-1:0] FULL_MASK=(1 << A) | (1 << (A-1));
 if(DEPTH<2 || (DEPTH & (DEPTH-1))!=0) begin : invalid_depth
  initial $fatal(1,"async FIFO depth must be a power of two >= 2");
 end
 logic [WIDTH-1:0] storage [0:DEPTH-1];
 logic [P-1:0] wbin,rbin;
 // Preserve named registered Gray nets for exact mapped/SDF path auditing.
 (* keep = "true" *) logic [P-1:0] wgray,rgray;
 logic [P-1:0] wnext,rnext,wgray_next,rgray_next;
 (* ASYNC_REG = "TRUE", keep = "true" *) logic [P-1:0] rgray_w1,rgray_w2;
 (* ASYNC_REG = "TRUE", keep = "true" *) logic [P-1:0] wgray_r1,wgray_r2;
 logic full,empty,push,pop;
 assign in_ready=wr_reset_n&&!full;
 assign out_valid=rd_reset_n&&!empty;
 assign push=in_valid&&in_ready;
 assign pop=out_valid&&out_ready;
 assign wnext=wbin+{{(P-1){1'b0}},push};
 assign rnext=rbin+{{(P-1){1'b0}},pop};
 assign wgray_next=wnext^(wnext>>1);
 assign rgray_next=rnext^(rnext>>1);
 assign out_data=storage[rbin[A-1:0]];
 // Do not reset memory: reset clears the pointers and invalidates all data.
 always_ff @(posedge wr_clock) if(push) storage[wbin[A-1:0]]<=in_data;
 always_ff @(posedge wr_clock or negedge wr_reset_n) begin
  if(!wr_reset_n)begin wbin<=0;wgray<=0;full<=0;rgray_w1<=0;rgray_w2<=0;end
  else begin
   rgray_w1<=rgray;rgray_w2<=rgray_w1;
   wbin<=wnext;wgray<=wgray_next;
   full<=wgray_next==(rgray_w2^FULL_MASK);
  end
 end
 always_ff @(posedge rd_clock or negedge rd_reset_n) begin
  if(!rd_reset_n)begin rbin<=0;rgray<=0;empty<=1;wgray_r1<=0;wgray_r2<=0;end
  else begin
   wgray_r1<=wgray;wgray_r2<=wgray_r1;
   rbin<=rnext;rgray<=rgray_next;
   empty<=rgray_next==wgray_r2;
  end
 end
endmodule
