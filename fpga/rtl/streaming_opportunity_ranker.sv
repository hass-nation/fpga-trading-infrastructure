`timescale 1ns/1ps
// Host supplies one descriptor per 38-byte market frame, in order, including
// frames with no eligible opportunity. Descriptor fields must be held while
// valid && !ready. A bad join/sequence invalidates the whole batch.
module streaming_opportunity_ranker #(
 parameter integer WIDTH=32, parameter integer K=4
)(
 input logic clock,reset_n,
 input logic batch_valid,output logic batch_ready,input logic [63:0] batch_first_sequence,
 input logic byte_valid,output logic byte_ready,input logic [7:0] byte_data,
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
 output logic [63:0] input_stall_cycles,result_stall_cycles
);
 localparam integer IW=96;
 localparam logic [1:0] IDLE=0,COLLECT=1,DRAIN=2,RESULT=3;
 logic [1:0] state;
 logic [5:0] byte_count;
 logic [63:0] expected_sequence;
 logic batch_error;
 logic [3:0] pending;
 logic [$clog2(K)-1:0] index;
 logic [$clog2(K+1)-1:0] count;
 logic decoder_ready,decoder_valid,decoder_malformed,decoder_take,join_bad,score_eligible,join_fire;
 logic [63:0] seq,unused_order;
 logic signed [63:0] unused_price,unused_quantity;
 logic [31:0] instrument;
 logic [7:0] unused_type;
 logic unused_side;
 logic score_ready,score_valid,score_out_valid,score_out_ready,score_sat,rank_fire;
 logic signed [WIDTH-1:0] scored,scored_gross,scored_fees,scored_qty;
 logic [IW-1:0] scored_instrument,scored_buy,scored_sell,ranked_instrument,ranked_buy,ranked_sell;
 logic selector_ready,selector_valid;
 logic signed [WIDTH-1:0] ranked_score,ranked_net,ranked_qty;
 assign batch_ready=state==IDLE;
 assign byte_ready=state==COLLECT&&byte_count<38&&decoder_ready;
 // The decoder may hold a completed frame indefinitely waiting for its descriptor.
 assign join_bad=decoder_malformed||(seq!=expected_sequence)||(descriptor_sequence!=seq)||
  (descriptor_eligible&&(gross_profit<=fees||fees<0||quantity<=0||quote_age<0||execution_latency<0||
   buy_venue==0||sell_venue==0||buy_venue==sell_venue));
 assign score_eligible=descriptor_eligible&&!batch_error&&!join_bad;
 assign descriptor_ready=state==COLLECT&&decoder_valid&&(!score_eligible||score_ready);
 assign decoder_take=descriptor_valid&&descriptor_ready;
 assign join_fire=decoder_take;
 assign score_valid=state==COLLECT&&decoder_valid&&descriptor_valid&&score_eligible;
 assign score_out_ready=rank_enable&&selector_ready;
 assign rank_fire=score_out_valid&&score_out_ready;
 binary_message_decoder decoder(
  .clock,.reset_n,.byte_valid(byte_valid&&state==COLLECT&&byte_count<38),.byte_ready(decoder_ready),.byte_data,
  .message_valid(decoder_valid),.message_ready(decoder_take),.output_sequence(seq),.order_id(unused_order),
  .price(unused_price),.quantity(unused_quantity),.instrument,.message_type(unused_type),.side(unused_side),
  .malformed(decoder_malformed),.accepted_byte_count(),.emitted_message_count(),.malformed_message_count());
 // Pack source sequence after instrument ID. Top-K's final ascending ID tie
 // break thus retains the earlier sequence for otherwise identical candidates.
 pipelined_saturating_score #(.WIDTH(WIDTH),.ID_WIDTH(IW)) scorer(
  .clock,.reset_n,.input_valid(score_valid),.input_ready(score_ready),
  .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
  .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
  .instrument_id({instrument,seq}),.buy_venue_id({64'b0,buy_venue}),.sell_venue_id({64'b0,sell_venue}),
  .output_valid(score_out_valid),.output_ready(score_out_ready),.score(scored),
  .output_gross_profit(scored_gross),.output_fees(scored_fees),.output_quantity(scored_qty),
  .output_instrument_id(scored_instrument),.output_buy_venue_id(scored_buy),.output_sell_venue_id(scored_sell),
  .saturated(score_sat),.cycle_count(),.accepted_count(),.emitted_count(),.stall_cycle_count(),.saturation_count());
 top_k_selector #(.WIDTH(WIDTH),.ID_WIDTH(IW),.K(K)) selector(
  .clock,.reset_n,.clear(batch_valid&&batch_ready),
  .candidate_valid(score_out_valid&&rank_enable),.candidate_ready(selector_ready),
  .candidate_score(scored),.candidate_net_profit(scored_gross-scored_fees),.candidate_quantity(scored_qty),
  .candidate_instrument(scored_instrument),.candidate_buy_venue(scored_buy),.candidate_sell_venue(scored_sell),
  .result_count(count),.result_index(index),.result_valid(selector_valid),.result_score(ranked_score),
  .result_net_profit(ranked_net),.result_quantity(ranked_qty),.result_instrument(ranked_instrument),
  .result_buy_venue(ranked_buy),.result_sell_venue(ranked_sell),.accepted_count(),.discarded_count());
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
   state<=IDLE;byte_count<=0;expected_sequence<=0;batch_error<=0;pending<=0;index<=0;
   frame_count<=0;candidate_count<=0;ranked_count<=0;saturated_count<=0;
   input_stall_cycles<=0;result_stall_cycles<=0;
  end else begin
   if(batch_valid&&batch_ready)begin
    state<=COLLECT;byte_count<=0;expected_sequence<=batch_first_sequence;batch_error<=batch_first_sequence==0;
    pending<=0;index<=0;frame_count<=0;candidate_count<=0;ranked_count<=0;saturated_count<=0;
    input_stall_cycles<=0;result_stall_cycles<=0;
   end else begin
    if(state!=IDLE&&byte_valid&&!byte_ready)input_stall_cycles<=input_stall_cycles+1;
    if(result_valid&&!result_ready)result_stall_cycles<=result_stall_cycles+1;
    if(byte_valid&&byte_ready)byte_count<=byte_count+1;
    if(join_fire)begin
     byte_count<=0;frame_count<=frame_count+1;
     // Wrapping the sequence within a batch is invalid.
     if(join_bad||(expected_sequence==64'hffffffffffffffff&&!descriptor_last))batch_error<=1;
     expected_sequence<=expected_sequence+1;
     if(descriptor_last)state<=DRAIN;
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
