module top_k_key_compare_formal #(parameter integer P=17,C=16)(
 input logic [P-1:0] a,b
);
 wire greater;
 top_k_key_compare #(.KEY_WIDTH(P),.CHUNK(C)) dut(.*);
 always @* assert(greater==(a>b));
endmodule

// Small-width sequential miter over arbitrary clears, input bubbles, data and
// queried rank index. Valid and zero-filled invalid output are both checked.
module top_k_parallel_formal #(parameter integer W=3,I=3,K=2)(
 input logic clock,reset_n,clear,candidate_valid,
 input logic signed [W-1:0] candidate_score,candidate_net_profit,candidate_quantity,
 input logic [I-1:0] candidate_instrument,candidate_buy_venue,candidate_sell_venue,
 input logic [$clog2(K)-1:0] result_index
);
 wire [1:0] ready,valid;
 wire [$clog2(K+1)-1:0] count[0:1];
 wire [63:0] accepted[0:1],discarded[0:1];
 wire signed [W-1:0] score[0:1],net[0:1],qty[0:1];
 wire [I-1:0] instr[0:1],buy[0:1],sell[0:1];
 top_k_selector #(.WIDTH(W),.ID_WIDTH(I),.K(K)) ref_dut(
  .clock,.reset_n,.clear,.candidate_valid,.candidate_ready(ready[0]),.candidate_score,.candidate_net_profit,
  .candidate_quantity,.candidate_instrument,.candidate_buy_venue,.candidate_sell_venue,.result_index,
  .result_count(count[0]),.result_valid(valid[0]),.result_score(score[0]),.result_net_profit(net[0]),.result_quantity(qty[0]),
  .result_instrument(instr[0]),.result_buy_venue(buy[0]),.result_sell_venue(sell[0]),.accepted_count(accepted[0]),.discarded_count(discarded[0]));
 top_k_parallel #(.WIDTH(W),.ID_WIDTH(I),.K(K),.CHUNK(3)) dut(
  .clock,.reset_n,.clear,.candidate_valid,.candidate_ready(ready[1]),.candidate_score,.candidate_net_profit,
  .candidate_quantity,.candidate_instrument,.candidate_buy_venue,.candidate_sell_venue,.result_index,
  .result_count(count[1]),.result_valid(valid[1]),.result_score(score[1]),.result_net_profit(net[1]),.result_quantity(qty[1]),
  .result_instrument(instr[1]),.result_buy_venue(buy[1]),.result_sell_venue(sell[1]),.accepted_count(accepted[1]),.discarded_count(discarded[1]));
 always @* if(reset_n)begin
  assert({ready[0],valid[0],count[0],accepted[0],discarded[0]}=={ready[1],valid[1],count[1],accepted[1],discarded[1]});
  assert({score[0],net[0],qty[0],instr[0],buy[0],sell[0]}=={score[1],net[1],qty[1],instr[1],buy[1],sell[1]});
 end
endmodule
