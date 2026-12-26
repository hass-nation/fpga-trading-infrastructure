`timescale 1ns/1ps
module packet_resynchronizer_tb;
 logic clock=0,reset_n=1;always #5 clock=~clock;
 logic in_valid=0,in_ready,in_sop,in_last,in_batch_last;
 logic [63:0] in_data,out_data,orphan_words,recovered_packets;
 logic [7:0] in_keep,out_keep;
 logic out_valid,out_ready=0,out_last,out_batch_last;
 packet_resynchronizer dut(.*);
 logic [73:0] expected[0:8],held;
 logic stalled=0;
 integer seen=0,stalls=0;
 always @(posedge clock) if(reset_n)begin
  if(stalled&&(!out_valid||{out_data,out_keep,out_last,out_batch_last}!==held))$fatal(1,"unstable output during stall");
  if(out_valid&&out_ready)begin
   if(seen>8||{out_data,out_keep,out_last,out_batch_last}!==expected[seen])$fatal(1,"output mismatch %0d",seen);
   seen<=seen+1;
  end
  if(out_valid&&!out_ready)stalls<=stalls+1;
  stalled<=out_valid&&!out_ready;held<={out_data,out_keep,out_last,out_batch_last};
 end
 task automatic put(input[63:0] data,input logic sop,last,bl);
  begin
   @(negedge clock);in_data=data;in_keep=last?8'h3f:8'hff;in_sop=sop;in_last=last;in_batch_last=bl;in_valid=1;
   do @(posedge clock);while(!in_ready);
   @(negedge clock);in_valid=0;
  end
 endtask
 initial begin
  expected[0]={64'd10,8'hff,2'b00};expected[1]={64'd11,8'hff,2'b00};
  expected[2]={64'd0,8'h00,2'b10};expected[3]={64'd20,8'hff,2'b00};
  expected[4]={64'd0,8'h00,2'b10};expected[5]={64'd30,8'h3f,2'b11};
  expected[6]={64'd40,8'h3f,2'b10};expected[7]={64'd50,8'hff,2'b00};
  expected[8]={64'd51,8'h3f,2'b11};
  #1;reset_n=0;repeat(3)@(negedge clock);reset_n=1;
  put(1,0,0,0);put(2,0,1,1); // orphans dropped even when sink not ready
  out_ready=1;put(10,1,0,0);put(11,0,0,0);
  out_ready=0;
  fork
   put(20,1,0,0);
   begin
    // Wait for the new input beat, not the previous delta-cycle output.
    wait(in_valid&&in_sop&&in_data==64'd20&&out_valid);repeat(5)begin @(posedge clock);if(in_ready||!out_last||out_keep!=0||out_batch_last)$fatal(1,"repair advanced while stalled");end
    @(negedge clock);out_ready=1;
   end
  join
  put(30,1,1,1);put(3,0,0,0);put(40,1,1,0);put(50,1,0,0);put(51,0,1,1);
  repeat(3)@(negedge clock);
  if(seen!=9||orphan_words!=3||recovered_packets!=2||stalls<5)$fatal(1,"coverage or count mismatch");
  $display("PASS packet SOP recovery: outputs=%0d orphans=%0d repairs=%0d stalled_cycles=%0d",seen,orphan_words,recovered_packets,stalls);
  $finish;
 end
 initial begin #100000;$fatal(1,"timeout");end
endmodule
