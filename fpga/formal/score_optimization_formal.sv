// Bounded sequential miter. Arbitrary operands/metadata/handshakes compare the
// original clamp & unretimed stage against optimized arithmetic after reset.
module score_optimization_formal #(
 parameter integer W=3,ID=3
)(
 input logic clock,reset_n,input_valid,output_ready,
 input logic signed[W-1:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
  gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight,
 input logic[ID-1:0] instrument_id,buy_venue_id,sell_venue_id
);
 wire [1:0] input_ready,output_valid,saturated;
 wire signed[W-1:0] score[0:1],out_gross[0:1],out_fees[0:1],out_qty[0:1];
 wire [ID-1:0] out_id[0:1],out_buy[0:1],out_sell[0:1];
 wire [63:0] accepted[0:1],emitted[0:1],stalls[0:1],saturations[0:1];
 for(genvar mode=0;mode<2;mode=mode+1)begin: m
  pipelined_saturating_score #(.WIDTH(W),.ID_WIDTH(ID),.OPTIMIZED(mode)) dut(
   .clock,.reset_n,.input_valid,.input_ready(input_ready[mode]),.output_ready,.output_valid(output_valid[mode]),
   .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
   .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
   .instrument_id,.buy_venue_id,.sell_venue_id,.score(score[mode]),.saturated(saturated[mode]),
   .output_gross_profit(out_gross[mode]),.output_fees(out_fees[mode]),.output_quantity(out_qty[mode]),
   .output_instrument_id(out_id[mode]),.output_buy_venue_id(out_buy[mode]),.output_sell_venue_id(out_sell[mode]),
   .cycle_count(),.accepted_count(accepted[mode]),.emitted_count(emitted[mode]),
   .stall_cycle_count(stalls[mode]),.saturation_count(saturations[mode]));
 end
 always @* if(reset_n)begin
  assert(input_ready[0]==input_ready[1]);assert(output_valid[0]==output_valid[1]);
  assert(accepted[0]==accepted[1]);assert(emitted[0]==emitted[1]);
  assert(stalls[0]==stalls[1]);assert(saturations[0]==saturations[1]);
  if(output_valid[0])begin
   assert({score[0],saturated[0],out_gross[0],out_fees[0],out_qty[0],out_id[0],out_buy[0],out_sell[0]}==
          {score[1],saturated[1],out_gross[1],out_fees[1],out_qty[1],out_id[1],out_buy[1],out_sell[1]});
  end
 end
endmodule

// Combinational arithmetic identity, over every possible full-width product
// and W+1-bit sum/difference (including values that no multiplier produces).
// This proves the overflow transformation for wide parameters independently
// of sequential handshakes or the multiplier implementation.
module score_clamp_formal #(parameter integer W=64)(
 input logic signed[2*W-1:0] product,
 input logic signed[W:0] extended
);
 localparam logic signed[W-1:0] MAXIMUM={1'b0,{(W-1){1'b1}}},MINIMUM={1'b1,{(W-1){1'b0}}};
 localparam logic signed[2*W-1:0] MAXPRODUCT={{W{1'b0}},MAXIMUM},MINPRODUCT={{W{1'b1}},MINIMUM};
 logic [W:0] old_product,new_product,old_extended,new_extended;
 always @* begin
  old_product=product>MAXPRODUCT?{1'b1,MAXIMUM}:product<MINPRODUCT?{1'b1,MINIMUM}:{1'b0,product[W-1:0]};
  new_product=product[2*W-1:W-1]!={(W+1){product[W-1]}}?{1'b1,product[2*W-1]?MINIMUM:MAXIMUM}:{1'b0,product[W-1:0]};
  old_extended=extended>$signed({1'b0,MAXIMUM})?{1'b1,MAXIMUM}:extended<$signed({1'b1,MINIMUM})?{1'b1,MINIMUM}:{1'b0,extended[W-1:0]};
  new_extended=extended[W]!=extended[W-1]?{1'b1,extended[W]?MINIMUM:MAXIMUM}:{1'b0,extended[W-1:0]};
  assert(old_product==new_product);assert(old_extended==new_extended);
 end
endmodule
