// Independent shift-register reference, arbitrary reset/input/output enables.
module registered_ready_fifo_formal #(parameter integer W=3)(
 input logic clock,reset_n,in_valid,out_ready,
 input logic [W-1:0] in_data
);
 wire in_ready,out_valid;
 wire [W-1:0] out_data;
 wire [1:0] level;
 registered_ready_fifo #(.WIDTH(W)) dut(.*);
 logic [2*W-1:0] reference,next_ref;
 logic [1:0] count,next_count;
 logic [5:0] accepted,emitted;
 logic established,push_ref,pop_ref;
 assign push_ref=in_valid&&count<2;
 assign pop_ref=out_ready&&count!=0;
 always @* begin
  next_ref=reference;next_count=count;
  if(pop_ref)begin next_ref=reference>>W;next_count=count-1'b1;end
  if(push_ref)begin next_ref[W*next_count+:W]=in_data;next_count=next_count+1'b1;end
 end
 always @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin count<=0;reference<=0;established<=0;accepted<=0;emitted<=0;end
  else begin
   count<=next_count;reference<=next_ref;established<=1;
   if(push_ref)accepted<=accepted+1'b1;
   if(pop_ref)emitted<=emitted+1'b1;
  end
 end
 always @* if(reset_n&&established)begin
  assert(level==count);
  assert(level<=2);
  assert(in_ready==(count<2));
  assert(out_valid==(count!=0));
  if(out_valid)assert(out_data==reference[W-1:0]);
  assert(6'(accepted-emitted)==6'(level));
 end
endmodule
