`timescale 1ns/1ps
// Host supplies one descriptor per 38-byte market frame, in order, including
// frames with no eligible opportunity. Descriptor fields must be held while
// valid && !ready. A bad join/sequence invalidates the whole batch.
module streaming_opportunity_ranker #(
 parameter integer WIDTH=32, parameter integer K=4, parameter integer OPTIMIZED_SCORE=1, SPLIT_PRODUCTS=0, PARALLEL_TOPK=0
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
 logic collecting,decoder_ready,decoder_valid,decoder_take,decoder_malformed;
 logic [63:0] seq;
 logic [31:0] instrument;
 logic [5:0] byte_count;
 assign byte_ready=collecting&&byte_count<38&&decoder_ready;
 binary_message_decoder decoder(
  .clock,.reset_n,.byte_valid(byte_valid&&collecting&&byte_count<38),.byte_ready(decoder_ready),.byte_data,
  .message_valid(decoder_valid),.message_ready(decoder_take),.output_sequence(seq),.order_id(),
  .price(),.quantity(),.instrument,.message_type(),.side(),.malformed(decoder_malformed),
  .accepted_byte_count(),.emitted_message_count(),.malformed_message_count());
 // The serial transport has no independent last marker. Its descriptor
 // remains authoritative for batch completion, preserving the old interface.
 opportunity_rank_core #(.WIDTH(WIDTH),.K(K),.OPTIMIZED_SCORE(OPTIMIZED_SCORE),.SPLIT_PRODUCTS(SPLIT_PRODUCTS),.PARALLEL_TOPK(PARALLEL_TOPK)) core(
  .clock,.reset_n,.batch_valid,.batch_ready,.batch_first_sequence,
  .frame_valid(decoder_valid),.frame_ready(decoder_take),.frame_sequence(seq),
  .frame_instrument(instrument),.frame_malformed(decoder_malformed),.frame_last(descriptor_last),.collecting,
  .descriptor_valid,.descriptor_ready,.descriptor_sequence,.descriptor_last,.descriptor_eligible,
  .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
  .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
  .buy_venue,.sell_venue,.rank_enable,.result_valid,.result_ready,.result_has_candidate,.result_last,.result_error,
  .result_sequence,.result_instrument,.result_buy_venue,.result_sell_venue,.result_score,.result_net_profit,.result_quantity,
  .frame_count,.candidate_count,.ranked_count,.saturated_count,.frame_stall_cycles(),.result_stall_cycles);
 always_ff @(posedge clock or negedge reset_n) begin
  if(!reset_n)begin byte_count<=0;input_stall_cycles<=0;end
  else if(batch_valid&&batch_ready)begin byte_count<=0;input_stall_cycles<=0;end
  else begin
   if(!batch_ready&&byte_valid&&!byte_ready)input_stall_cycles<=input_stall_cycles+1;
   if(byte_valid&&byte_ready)byte_count<=byte_count+1;
   if(decoder_valid&&decoder_take)byte_count<=0;
  end
 end
endmodule
