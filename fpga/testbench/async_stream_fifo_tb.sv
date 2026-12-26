`timescale 1ns/1ps
module async_stream_fifo_tb;
 parameter integer DEPTH=8;
 logic wr_clock=0,rd_clock=0,async_reset_n=1,wr_reset_n,rd_reset_n;
 logic wr_run=1,rd_run=1;
 integer wh=3,rh=7;
 initial begin if($value$plusargs("wh=%d",wh))begin end forever begin #(wh);if(wr_run)wr_clock=~wr_clock;end end
 initial begin if($value$plusargs("rh=%d",rh))begin end #1;forever begin #(rh);if(rd_run)rd_clock=~rd_clock;end end
 logic in_valid=0,in_ready,out_valid,out_ready=0;
 logic [31:0] in_data,out_data;
 logic [31:0] held;
 logic stalled=0;
 integer writes=0,reads=0,write_ticks=0,read_ticks=0,full_cycles=0,stall_cycles=0;
 integer epoch=0,limit=0;
 logic traffic=0,consume=0;
 cdc_reset_sync wr(.clock(wr_clock),.async_reset_n,.reset_n(wr_reset_n));
 cdc_reset_sync rd(.clock(rd_clock),.async_reset_n,.reset_n(rd_reset_n));
 async_stream_fifo #(.WIDTH(32),.DEPTH(DEPTH)) dut(.*);
 function automatic [31:0] value(input integer e,i);
  value=32'hc00d0000 ^ (32'(e)<<20) ^ (32'(i)*32'h9e3779b9);
 endfunction
 // Producers hold the current sequence while stalled; receiver checks
 // independent expected sequence, without sharing mutable queue state.
 always @(negedge wr_clock) begin
  if(!wr_reset_n||!traffic||writes>=limit)in_valid=0;
  else if(!in_valid||prev_fire)begin
   in_valid=(write_ticks%13!=5);in_data=value(epoch,writes);
  end
 end
 logic prev_fire=0;
 always @(posedge wr_clock or negedge wr_reset_n) begin
  if(!wr_reset_n)begin writes<=0;write_ticks<=0;full_cycles<=0;prev_fire<=0;end
  else begin
   write_ticks<=write_ticks+1;prev_fire<=in_valid&&in_ready;
   if(in_valid&&in_ready)writes<=writes+1;
   if(in_valid&&!in_ready)full_cycles<=full_cycles+1;
  end
 end
 always @(negedge rd_clock)out_ready=rd_reset_n&&consume&&(read_ticks%17<8||read_ticks%17==15);
 always @(posedge rd_clock or negedge rd_reset_n)begin
  if(!rd_reset_n)begin reads<=0;read_ticks<=0;stalled<=0;stall_cycles<=0;held<=0;end
  else begin
   read_ticks<=read_ticks+1;
   if(stalled&&(!out_valid||out_data!==held))$fatal(1,"stalled output changed");
   if(out_valid&&out_ready)begin
    if(out_data!==value(epoch,reads))$fatal(1,"FIFO sequence mismatch index=%0d expected=%h got=%h",reads,value(epoch,reads),out_data);
    if(reads>=limit)$fatal(1,"unexpected output after drain");
    reads<=reads+1;
   end
   stalled<=out_valid&&!out_ready;held<=out_data;
   if(out_valid&&!out_ready)stall_cycles<=stall_cycles+1;
  end
 end
 task automatic reset_epoch;
  begin
   traffic=0;consume=0;async_reset_n=0;#2;
   if(in_ready||out_valid)$fatal(1,"handshake exposed during reset");
   epoch=epoch+1;#31;async_reset_n=1;
  end
 endtask
 initial begin
  #1;reset_epoch();wait(wr_reset_n&&rd_reset_n);
  // Fill with consumer completely stopped; all DEPTH entries usable.
  limit=DEPTH+12;traffic=1;wait(writes==DEPTH);wait(out_valid);repeat(8)@(negedge wr_clock);
  if(writes!=DEPTH||in_ready||!out_valid)$fatal(1,"full flag or capacity failure");
  // Flush full FIFO while read clock is stopped, restart writer first.
  @(negedge rd_clock);rd_run=0;reset_epoch();wait(wr_reset_n);
  if(rd_reset_n||out_valid)$fatal(1,"stopped reader released without clock");
  limit=DEPTH+12;traffic=1;wait(writes==DEPTH);repeat(6)@(negedge wr_clock);
  if(in_ready||writes!=DEPTH)$fatal(1,"writer overran stopped reader");
  rd_run=1;wait(rd_reset_n);consume=1;wait(reads==limit);traffic=0;
  repeat(8)@(negedge rd_clock);if(out_valid)$fatal(1,"stale/duplicate after drain");
  // Long independent clock traffic with stalls and many pointer wraps.
  @(negedge rd_clock);reset_epoch();wait(wr_reset_n&&rd_reset_n);
  limit=2048;traffic=1;wait(writes==DEPTH);repeat(8)@(negedge wr_clock);consume=1;wait(reads==limit);traffic=0;
  repeat(8)@(negedge rd_clock);
  if(out_valid||writes!=limit||stall_cycles==0||full_cycles==0)$fatal(1,"drain/stall coverage");
  $display("PASS async FIFO depth=%0d wr_half=%0d rd_half=%0d transfers=%0d full_cycles=%0d stalled_reads=%0d reset_with_stopped_clock",DEPTH,wh,rh,reads,full_cycles,stall_cycles);
  $finish;
 end
 initial begin #5000000;$fatal(1,"timeout depth=%0d writes=%0d reads=%0d",DEPTH,writes,reads);end
endmodule
