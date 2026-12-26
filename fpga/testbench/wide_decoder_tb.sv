`timescale 1ns/1ps
module wide_decoder_tb;
 logic clock=0,reset_n=0;always #5 clock=~clock;
 logic word_valid=0,word_ready,word_last,word_batch_last;
 logic[63:0] word_data;logic[7:0] word_keep;
 logic frame_valid,frame_ready=0,frame_malformed,frame_batch_last;
 logic[303:0] frame_data;
 wide_market_frame_decoder dut(.*);
 reg[303:0] legal={16'h0103,32'haabbccdd,64'd25,-64'sd17,64'd9,64'h0102030405060708};
 task automatic put(input[63:0] data,input[7:0] keep,input logic last,bl);
  begin
   word_data=data;word_keep=keep;word_last=last;word_batch_last=bl;word_valid=1;
   do @(posedge clock);while(!word_ready);
   @(negedge clock);word_valid=0;
  end
 endtask
 task automatic packet(input integer variant);
  reg[319:0] p;integer j;
  begin
   p={16'hbeef,legal};
   for(j=0;j<5;j=j+1)put(p[j*64+:64],j==4?(variant==1?8'hff:8'h3f):(variant==2&&j==2?8'h7f:8'hff),
    j==4&&variant!=3,(j==4&&variant!=3)||(variant==4&&j==1));
   if(variant==3)begin put(64'hdeadbeef,8'hff,0,0);put(64'h12,8'h01,1,1);end
  end
 endtask
 task automatic check_frame(input logic malformed,input logic last,input logic check_data);
  reg[305:0] stable;
  begin
   if(!frame_valid||frame_malformed!==malformed||frame_batch_last!==last)$fatal(1,"frame flags");
   if(check_data&&frame_data!==legal)$fatal(1,"little-endian word assembly");
   stable={frame_data,frame_malformed,frame_batch_last};
   repeat(5)begin @(posedge clock);#1;if(!frame_valid||word_ready||{frame_data,frame_malformed,frame_batch_last}!==stable)$fatal(1,"stalled frame changed");end
   @(negedge clock);frame_ready=1;@(posedge clock);@(negedge clock);frame_ready=0;
   if(frame_valid)$fatal(1,"frame duplicated");
  end
 endtask
 integer i;
 initial begin
  repeat(3)@(negedge clock);reset_n=1;
  packet(0);check_frame(0,1,1);
  for(i=1;i<=4;i=i+1)begin packet(i);check_frame(1,1,0);packet(0);check_frame(0,1,1);end
  put(1,8'h01,1,0);check_frame(1,0,0);
  put(legal[63:0],8'hff,0,0);
  reset_n=0;repeat(2)@(negedge clock);reset_n=1;
  packet(0);check_frame(0,1,1);
  $display("PASS wide decoder endian, malformed lengths, keep, last marker, stalls, reset");$finish;
 end
 initial begin #100000;$fatal(1,"timeout");end
endmodule
