`timescale 1ns/1ps
// Standalone scan harness, integrated ranker key dimensions: 32-bit signed
// score/net/quantity, 32-bit venues, 96-bit instrument+sequence, K=4.
module ecp5_topk_target #(parameter integer PARALLEL_TOPK=0)(
 input logic clock,reset_n,shift_in,shift_enable,apply,capture,shift_out,
 output logic serial_out
);
 localparam integer W=32,I=96,K=4, IN=3*W+I+64+4, OUT=3*W+I+64+4;
 logic [IN-1:0] stimulus,active;
 logic [OUT-1:0] observed;
 logic signed [W-1:0] candidate_score,candidate_net_profit,candidate_quantity;
 logic signed [W-1:0] result_score,result_net_profit,result_quantity;
 logic [I-1:0] candidate_instrument,result_instrument,result_buy_venue,result_sell_venue;
 logic [31:0] buy,sell;
 logic candidate_valid,clear,candidate_ready,result_valid;
 logic [1:0] result_index;
 logic [2:0] result_count;
 assign {candidate_score,candidate_net_profit,candidate_quantity,candidate_instrument,buy,sell,candidate_valid,clear,result_index}=active;
 assign serial_out=observed[0];
 always_ff @(posedge clock or negedge reset_n)
  if(!reset_n)begin stimulus<=0;active<=0;observed<=0;end
  else begin
   if(shift_enable)stimulus<={stimulus[IN-2:0],shift_in};
   if(apply)active<=stimulus;
   if(capture)observed<={result_score,result_net_profit,result_quantity,result_instrument,result_buy_venue[31:0],result_sell_venue[31:0],result_valid,result_count};
   else if(shift_out)observed<={1'b0,observed[OUT-1:1]};
  end
 if(PARALLEL_TOPK)begin : parallel_rank
  top_k_parallel #(.WIDTH(W),.ID_WIDTH(I),.K(K)) dut(
    .clock,.reset_n,.clear,.candidate_valid,.candidate_ready,.candidate_score,.candidate_net_profit,.candidate_quantity,
    .candidate_instrument,.candidate_buy_venue({64'b0,buy}),.candidate_sell_venue({64'b0,sell}),
    .result_index,.result_count,.result_valid,.result_score,.result_net_profit,.result_quantity,
    .result_instrument,.result_buy_venue,.result_sell_venue,.accepted_count(),.discarded_count());
 end else begin : legacy_rank
  top_k_selector #(.WIDTH(W),.ID_WIDTH(I),.K(K)) dut(
    .clock,.reset_n,.clear,.candidate_valid,.candidate_ready,.candidate_score,.candidate_net_profit,.candidate_quantity,
    .candidate_instrument,.candidate_buy_venue({64'b0,buy}),.candidate_sell_venue({64'b0,sell}),
    .result_index,.result_count,.result_valid,.result_score,.result_net_profit,.result_quantity,
    .result_instrument,.result_buy_venue,.result_sell_venue,.accepted_count(),.discarded_count());
 end
endmodule
