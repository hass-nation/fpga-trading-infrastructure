`timescale 1ns/1ps
module registered_ready_fifo_tb;
 parameter integer W=32;
 localparam integer N=4096;
 logic clock=0,reset_n=1,in_valid=0,out_ready=0;
 always #10 clock=~clock;
 logic [W-1:0] in_data,out_data,expected;
 logic in_ready,out_valid;
 logic [1:0] level;
 registered_ready_fifo #(.WIDTH(W)) dut(.*);
 integer fd,rc,cycle,r,v,rd,pre,ir,ov,post,pushes=0,pops=0,full_pops=0,both=0,full_resets=0;
 logic prev_block=0;
 logic [W-1:0] prev_data;
 string filename;
 initial begin
  if(!$value$plusargs("vectors=%s",filename))$fatal(1,"missing vectors file");
  fd=$fopen(filename,"r");if(!fd)$fatal(1,"open failed");
  for(cycle=0;cycle<N;cycle=cycle+1)begin
   @(negedge clock);
   rc=$fscanf(fd,"%d %d %d %h %d %d %d %h %d",r,v,rd,in_data,pre,ir,ov,expected,post);
   if(rc!=9)$fatal(1,"bad oracle row %0d",cycle);
   if(!r&&level==2)full_resets+=1;
   reset_n=r!=0;in_valid=v!=0;out_ready=rd!=0;#1;
   if(level!==2'(pre)||in_ready!==(ir!=0)||out_valid!==(ov!=0)||(out_valid&&out_data!==expected))
    $fatal(1,"pre-state mismatch cycle=%0d level=%0d data=%h expected=%h",cycle,level,out_data,expected);
   if(reset_n&&prev_block&&(!out_valid||out_data!==prev_data))$fatal(1,"stalled head changed");
   // Flip sink readiness without crossing a clock edge, check ready,
   // output validity/data and registered occupancy are independent.
   out_ready=!out_ready;#1;
   if(in_ready!==(ir!=0)||level!==2'(pre)||out_valid!==(ov!=0)||(out_valid&&out_data!==expected))
    $fatal(1,"combinational downstream coupling");
   out_ready=rd!=0;#1;
   if(reset_n)begin
    if(in_valid&&in_ready)pushes+=1;
    if(out_valid&&out_ready)pops+=1;
    if(in_valid&&in_ready&&out_valid&&out_ready)both+=1;
    if(level==2&&out_valid&&out_ready)full_pops+=1;
   end
   prev_block=reset_n&&out_valid&&!out_ready;prev_data=out_data;
   @(posedge clock);#1;
   if(level!==2'(post))$fatal(1,"post-state mismatch cycle=%0d",cycle);
  end
  rc=$fscanf(fd,"%d",r);if(rc==1)$fatal(1,"extra rows");$fclose(fd);
  if(!pushes||!pops||!both||!full_pops||!full_resets)$fatal(1,"missing required coverage");
  $display("PASS registered-ready FIFO width=%0d cycles=%0d pushes=%0d pops=%0d simultaneous=%0d full_pop=%0d full_reset=%0d",W,N,pushes,pops,both,full_pops,full_resets);
  $finish;
 end
 initial begin #1000000;$fatal(1,"timeout");end
endmodule
