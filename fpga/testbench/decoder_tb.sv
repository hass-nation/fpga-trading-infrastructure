`timescale 1ns/1ps
module decoder_tb;
 logic clock=0,reset_n=0,byte_valid=0,message_ready=0;logic byte_ready,message_valid,side,malformed;logic[7:0]byte_data,message_type;logic[63:0]decoded_sequence,order_id,accepted,emitted,bad;logic signed[63:0]price,quantity;logic[31:0]instrument;
 always #5 clock=~clock;
 binary_message_decoder dut(.clock,.reset_n,.byte_valid,.byte_ready,.byte_data,.message_valid,.message_ready,.output_sequence(decoded_sequence),.order_id,.price,.quantity,.instrument,.message_type,.side,.malformed,.accepted_byte_count(accepted),.emitted_message_count(emitted),.malformed_message_count(bad));
 task send_byte(input[7:0]v);begin @(negedge clock);byte_data=v;byte_valid=1;while(!byte_ready)@(negedge clock);@(negedge clock);byte_valid=0;end endtask
 task send64(input[63:0]v);integer j;begin for(j=0;j<8;j=j+1)send_byte(v[j*8+:8]);end endtask
 task send32(input[31:0]v);integer j;begin for(j=0;j<4;j=j+1)send_byte(v[j*8+:8]);end endtask
 initial begin repeat(3)@(negedge clock);reset_n=1;send64(64'h0102030405060708);send64(9);send64(-64'sd17);send64(25);send32(32'haabbccdd);send_byte(3);send_byte(1);wait(message_valid);#1;
  if(decoded_sequence!==64'h0102030405060708||order_id!==9||price!==-17||quantity!==25||instrument!==32'haabbccdd||message_type!==3||!side||malformed)$fatal(1,"decode mismatch");
  repeat(3)begin @(posedge clock);#1;if(!message_valid||decoded_sequence!==64'h0102030405060708)$fatal(1,"output not held");end
  @(negedge clock);message_ready=1;@(posedge clock);#1;@(negedge clock);message_ready=0;
  send64(0);send64(0);send64(0);send64(0);send32(0);send_byte(9);send_byte(2);wait(message_valid);#1;if(!malformed||bad!==1)$fatal(1,"malformed not detected");
  @(negedge clock);message_ready=1;@(posedge clock);#1;if(accepted!==76||emitted!==2)$fatal(1,"counter mismatch a=%0d e=%0d",accepted,emitted);$display("PASS decoder");$finish;end
 initial begin #100000;$fatal(1,"timeout");end
endmodule
