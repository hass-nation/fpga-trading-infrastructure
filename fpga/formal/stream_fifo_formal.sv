// Independent shift-register reference: arbitrary data, pushes and pops
// for any legal ready/valid input trace. The model is structurally different
// from the circular-pointer FIFO.
module stream_fifo_formal #(
 parameter integer DEPTH=3,WIDTH=3
)(
 input logic clock,reset_n,in_valid,out_ready,
 input logic[WIDTH-1:0]in_data
);
 localparam CW=$clog2(DEPTH+1);
 logic in_ready,out_valid;
 logic[WIDTH-1:0]out_data;
 logic[CW-1:0]level,ref_level,next_level;
 logic[WIDTH*DEPTH-1:0] reference,next_reference;
 logic established,push_ref,pop_ref;
 stream_fifo #(.WIDTH(WIDTH),.DEPTH(DEPTH)) dut(.*);
 assign push_ref=in_valid&&(ref_level<DEPTH||(ref_level!=0&&out_ready));
 assign pop_ref=ref_level!=0&&out_ready;
 always @* begin
  next_reference=reference;next_level=ref_level;
  if(pop_ref)begin next_reference=reference>>WIDTH;next_level=ref_level-1'b1;end
  if(push_ref)begin
   next_reference[WIDTH*next_level+:WIDTH]=in_data;
   next_level=next_level+1'b1;
  end
 end
 always @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin ref_level<=0;reference<=0;established<=0;end
  else begin ref_level<=next_level;reference<=next_reference;established<=1;end
 end
 always @* if(reset_n&&established)begin
  assert(level==ref_level);
  assert(level<=DEPTH);
  assert(out_valid==(ref_level!=0));
  assert(in_ready==(ref_level<DEPTH||(ref_level!=0&&out_ready)));
  if(out_valid)assert(out_data==reference[WIDTH-1:0]);
 end
endmodule
