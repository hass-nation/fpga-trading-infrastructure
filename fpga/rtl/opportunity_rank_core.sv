`timescale 1ns/1ps
// Shared frame/descriptor join and scoring engine. frame_last is authoritative.
module opportunity_rank_core #(
 parameter integer WIDTH=32, parameter integer K=4, parameter integer OPTIMIZED_SCORE=1, parameter integer SPLIT_PRODUCTS=0, parameter integer PARALLEL_TOPK=0
)(
 input logic clock,reset_n,
 input logic batch_valid,output logic batch_ready,input logic [63:0] batch_first_sequence,
 input logic frame_valid,output logic frame_ready,
 input logic [63:0] frame_sequence,input logic [31:0] frame_instrument,
 input logic frame_malformed,frame_last,
 output logic collecting,
 input logic descriptor_valid,output logic descriptor_ready,
 input logic [63:0] descriptor_sequence,input logic descriptor_last,descriptor_eligible,
 input logic signed [WIDTH-1:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
 input logic signed [WIDTH-1:0] gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight,
 input logic [31:0] buy_venue,sell_venue,
 // Can pause the ranking sink independently; normally tied high.
 input logic rank_enable,
 output logic result_valid,input logic result_ready,
 output logic result_has_candidate,result_last,result_error,
 output logic [63:0] result_sequence,output logic [31:0] result_instrument,result_buy_venue,result_sell_venue,
 output logic signed [WIDTH-1:0] result_score,result_net_profit,result_quantity,
 output logic [63:0] frame_count,candidate_count,ranked_count,saturated_count,
 output logic [63:0] frame_stall_cycles,result_stall_cycles
);
 localparam integer IW=96;
 localparam logic [1:0] IDLE=0,COLLECT=1,DRAIN=2,RESULT=3;
 logic [1:0] state;
 logic [63:0] expected_sequence;
 logic batch_error;
 logic [3:0] pending; // Both supported capacities fit; value tracks accepted minus ranked.
 logic [$clog2(K)-1:0] index;
 logic [$clog2(K+1)-1:0] count;
 logic join_bad,score_eligible,join_fire;
 logic score_ready,score_valid,score_out_valid,score_out_ready,score_sat,rank_fire;
 logic signed [WIDTH-1:0] scored,scored_gross,scored_fees,scored_qty;
 logic [IW-1:0] scored_instrument,scored_buy,scored_sell,ranked_instrument,ranked_buy,ranked_sell;
 logic selector_ready,selector_valid;
 logic signed [WIDTH-1:0] ranked_score,ranked_net,ranked_qty;
 assign batch_ready=state==IDLE;
 assign collecting=state==COLLECT;
 assign join_bad=frame_malformed||(frame_sequence!=expected_sequence)||
  (descriptor_sequence!=frame_sequence)||(descriptor_last!=frame_last)||
  (descriptor_eligible&&(gross_profit<=fees||fees<0||quantity<=0||quote_age<0||execution_latency<0||
   buy_venue==0||sell_venue==0||buy_venue==sell_venue));
 assign score_eligible=descriptor_eligible&&!batch_error&&!join_bad;
 // Each handshake consumes exactly one matching frame and descriptor.
 assign descriptor_ready=collecting&&frame_valid&&(!score_eligible||score_ready);
 assign frame_ready=collecting&&descriptor_valid&&(!score_eligible||score_ready);
 assign join_fire=frame_valid&&frame_ready;
 assign score_valid=collecting&&frame_valid&&descriptor_valid&&score_eligible;
 assign score_out_ready=rank_enable&&selector_ready;
 assign rank_fire=score_out_valid&&score_out_ready;
 // Pack source sequence after instrument ID. Top-K's final ascending ID tie
 // break thus retains the earlier sequence for otherwise identical candidates.
 if(SPLIT_PRODUCTS)begin : split_score
 dsp_pipelined_saturating_score #(.WIDTH(WIDTH),.ID_WIDTH(IW)) scorer(
  .clock,.reset_n,.input_valid(score_valid),.input_ready(score_ready),
  .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
  .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
  .instrument_id({frame_instrument,frame_sequence}),.buy_venue_id({64'b0,buy_venue}),.sell_venue_id({64'b0,sell_venue}),
  .output_valid(score_out_valid),.output_ready(score_out_ready),.score(scored),
  .output_gross_profit(scored_gross),.output_fees(scored_fees),.output_quantity(scored_qty),
  .output_instrument_id(scored_instrument),.output_buy_venue_id(scored_buy),.output_sell_venue_id(scored_sell),
  .saturated(score_sat),.cycle_count(),.accepted_count(),.emitted_count(),.stall_cycle_count(),.saturation_count());
 end else begin : six_score
 pipelined_saturating_score #(.WIDTH(WIDTH),.ID_WIDTH(IW),.OPTIMIZED(OPTIMIZED_SCORE)) scorer(
  .clock,.reset_n,.input_valid(score_valid),.input_ready(score_ready),
  .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
  .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
  .instrument_id({frame_instrument,frame_sequence}),.buy_venue_id({64'b0,buy_venue}),.sell_venue_id({64'b0,sell_venue}),
  .output_valid(score_out_valid),.output_ready(score_out_ready),.score(scored),
  .output_gross_profit(scored_gross),.output_fees(scored_fees),.output_quantity(scored_qty),
  .output_instrument_id(scored_instrument),.output_buy_venue_id(scored_buy),.output_sell_venue_id(scored_sell),
  .saturated(score_sat),.cycle_count(),.accepted_count(),.emitted_count(),.stall_cycle_count(),.saturation_count());
 end
 // Keep the original selector instance for the legacy elaboration, with
 // constant selection of alternative results. An unobserved legacy instance
 // in parallel mode is optimized away by synthesis.
 logic legacy_ready,legacy_valid;
 logic [$clog2(K+1)-1:0] legacy_count;
 logic signed [WIDTH-1:0] legacy_score,legacy_net,legacy_qty;
 logic [IW-1:0] legacy_instrument,legacy_buy,legacy_sell;
 top_k_selector #(.WIDTH(WIDTH),.ID_WIDTH(IW),.K(K)) selector(
  .clock,.reset_n,.clear(batch_valid&&batch_ready),
  .candidate_valid(!PARALLEL_TOPK&&score_out_valid&&rank_enable),.candidate_ready(legacy_ready),
  .candidate_score(scored),.candidate_net_profit(scored_gross-scored_fees),.candidate_quantity(scored_qty),
  .candidate_instrument(scored_instrument),.candidate_buy_venue(scored_buy),.candidate_sell_venue(scored_sell),
  .result_count(legacy_count),.result_index(index),.result_valid(legacy_valid),.result_score(legacy_score),
  .result_net_profit(legacy_net),.result_quantity(legacy_qty),.result_instrument(legacy_instrument),
  .result_buy_venue(legacy_buy),.result_sell_venue(legacy_sell),.accepted_count(),.discarded_count());
 if(PARALLEL_TOPK)begin : parallel_rank
 top_k_parallel #(.WIDTH(WIDTH),.ID_WIDTH(IW),.K(K)) selector(
  .clock,.reset_n,.clear(batch_valid&&batch_ready),
  .candidate_valid(score_out_valid&&rank_enable),.candidate_ready(selector_ready),
  .candidate_score(scored),.candidate_net_profit(scored_gross-scored_fees),.candidate_quantity(scored_qty),
  .candidate_instrument(scored_instrument),.candidate_buy_venue(scored_buy),.candidate_sell_venue(scored_sell),
  .result_count(count),.result_index(index),.result_valid(selector_valid),.result_score(ranked_score),
  .result_net_profit(ranked_net),.result_quantity(ranked_qty),.result_instrument(ranked_instrument),
  .result_buy_venue(ranked_buy),.result_sell_venue(ranked_sell),.accepted_count(),.discarded_count());
 end else begin : legacy_rank
  assign selector_ready=legacy_ready;
  assign selector_valid=legacy_valid;
  assign count=legacy_count;
  assign ranked_score=legacy_score;
  assign ranked_net=legacy_net;
  assign ranked_qty=legacy_qty;
  assign ranked_instrument=legacy_instrument;
  assign ranked_buy=legacy_buy;
  assign ranked_sell=legacy_sell;
 end
 assign result_valid=state==RESULT;
 assign result_error=batch_error;
 assign result_has_candidate=result_valid&&!batch_error&&selector_valid;
 assign result_last=result_valid&&(!result_has_candidate||({1'b0,index}+1>=count));
 assign result_sequence=result_has_candidate?ranked_instrument[63:0]:64'b0;
 assign result_instrument=result_has_candidate?ranked_instrument[95:64]:32'b0;
 assign result_buy_venue=result_has_candidate?ranked_buy[31:0]:32'b0;
 assign result_sell_venue=result_has_candidate?ranked_sell[31:0]:32'b0;
 assign result_score=result_has_candidate?ranked_score:'0;
 assign result_net_profit=result_has_candidate?ranked_net:'0;
 assign result_quantity=result_has_candidate?ranked_qty:'0;
 always_ff @(posedge clock or negedge reset_n) begin
  if(!reset_n)begin
   state<=IDLE;expected_sequence<=0;batch_error<=0;pending<=0;index<=0;
   frame_count<=0;candidate_count<=0;ranked_count<=0;saturated_count<=0;
   frame_stall_cycles<=0;result_stall_cycles<=0;
  end else begin
   if(batch_valid&&batch_ready)begin
    state<=COLLECT;expected_sequence<=batch_first_sequence;batch_error<=batch_first_sequence==0;
    pending<=0;index<=0;frame_count<=0;candidate_count<=0;ranked_count<=0;saturated_count<=0;
    frame_stall_cycles<=0;result_stall_cycles<=0;
   end else begin
    if(state==COLLECT&&frame_valid&&!frame_ready)frame_stall_cycles<=frame_stall_cycles+1;
    if(result_valid&&!result_ready)result_stall_cycles<=result_stall_cycles+1;
    if(join_fire)begin
     frame_count<=frame_count+1;
     // Wrapping the sequence within a batch is invalid.
     if(join_bad||(expected_sequence==64'hffffffffffffffff&&!frame_last))batch_error<=1;
     expected_sequence<=expected_sequence+1;
     if(frame_last)state<=DRAIN;
    end
    if(score_valid&&score_ready)candidate_count<=candidate_count+1;
    if(rank_fire)begin ranked_count<=ranked_count+1;if(score_sat)saturated_count<=saturated_count+1;end
    case({score_valid&&score_ready,rank_fire})
     2'b10:pending<=pending+1;
     2'b01:pending<=pending-1;
     default:pending<=pending;
    endcase
    if(state==DRAIN&&pending==0)begin state<=RESULT;index<=0;end
    if(result_valid&&result_ready)begin
     if(result_last)state<=IDLE;
     else index<=index+1;
    end
   end
  end
 end
endmodule
