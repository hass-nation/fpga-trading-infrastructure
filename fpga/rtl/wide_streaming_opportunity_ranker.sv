`timescale 1ns/1ps
module wide_streaming_opportunity_ranker #(
 parameter integer WIDTH=32,K=4,FIFO_DEPTH=4,OPTIMIZED_SCORE=1, SPLIT_PRODUCTS=0, PARALLEL_TOPK=0
)(
 input logic clock,reset_n,
 input logic batch_valid,output logic batch_ready,input logic [63:0] batch_first_sequence,
 input logic word_valid,output logic word_ready,input logic [63:0] word_data,
 input logic [7:0] word_keep,input logic word_last,word_batch_last,
 input logic descriptor_valid,output logic descriptor_ready,
 input logic [63:0] descriptor_sequence,input logic descriptor_last,descriptor_eligible,
 input logic signed [WIDTH-1:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
 input logic signed [WIDTH-1:0] gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight,
 input logic [31:0] buy_venue,sell_venue,input logic rank_enable,
 output logic result_valid,input logic result_ready,
 output logic result_has_candidate,result_last,result_error,
 output logic [63:0] result_sequence,output logic [31:0] result_instrument,result_buy_venue,result_sell_venue,
 output logic signed [WIDTH-1:0] result_score,result_net_profit,result_quantity,
 output logic [63:0] frame_count,candidate_count,ranked_count,saturated_count,
 output logic [63:0] accepted_word_count,input_stall_cycles,frame_stall_cycles,result_stall_cycles,
 output logic [$clog2(FIFO_DEPTH+1)-1:0] fifo_level,fifo_high_water
);
 logic collecting,ingress_closed,decoder_ready,decoded_valid,decoded_ready,decoded_bad,decoded_last;
 logic [303:0] decoded_data;
 logic frame_valid,frame_ready;
 logic [97:0] frame_payload;
 assign word_ready=collecting&&!ingress_closed&&decoder_ready;
 wide_market_frame_decoder decoder(
  .clock,.reset_n,.word_valid(word_valid&&collecting&&!ingress_closed),.word_ready(decoder_ready),
  .word_data,.word_keep,.word_last,.word_batch_last,
  .frame_valid(decoded_valid),.frame_ready(decoded_ready),.frame_data(decoded_data),
  .frame_malformed(decoded_bad),.frame_batch_last(decoded_last));
 // Only sequence and instrument are needed by the ranker. Store all
 // validated metadata, not the unused order/price/quantity payload.
 stream_fifo #(.WIDTH(98),.DEPTH(FIFO_DEPTH)) frames(
  .clock,.reset_n,.in_valid(decoded_valid),.in_ready(decoded_ready),
  .in_data({decoded_last,decoded_bad,decoded_data[287:256],decoded_data[63:0]}),
  .out_valid(frame_valid),.out_ready(frame_ready),.out_data(frame_payload),.level(fifo_level));
 opportunity_rank_core #(.WIDTH(WIDTH),.K(K),.OPTIMIZED_SCORE(OPTIMIZED_SCORE),.SPLIT_PRODUCTS(SPLIT_PRODUCTS),.PARALLEL_TOPK(PARALLEL_TOPK)) core(
  .clock,.reset_n,.batch_valid,.batch_ready,.batch_first_sequence,.collecting,
  .frame_valid,.frame_ready,.frame_sequence(frame_payload[63:0]),.frame_instrument(frame_payload[95:64]),
  .frame_malformed(frame_payload[96]),.frame_last(frame_payload[97]),
  .descriptor_valid,.descriptor_ready,.descriptor_sequence,.descriptor_last,.descriptor_eligible,
  .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
  .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
  .buy_venue,.sell_venue,.rank_enable,.result_valid,.result_ready,.result_has_candidate,.result_last,.result_error,
  .result_sequence,.result_instrument,.result_buy_venue,.result_sell_venue,.result_score,.result_net_profit,.result_quantity,
  .frame_count,.candidate_count,.ranked_count,.saturated_count,.frame_stall_cycles,.result_stall_cycles);
 always_ff @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin ingress_closed<=0;accepted_word_count<=0;input_stall_cycles<=0;fifo_high_water<=0;end
  else if(batch_valid&&batch_ready)begin ingress_closed<=0;accepted_word_count<=0;input_stall_cycles<=0;fifo_high_water<=0;end
  else begin
   // A wire marker, not a possibly mismatched host descriptor, closes ingress.
   if(word_valid&&word_ready)begin
    accepted_word_count<=accepted_word_count+1;
    if(word_last&&word_batch_last)ingress_closed<=1;
   end
   if(!batch_ready&&word_valid&&!word_ready)input_stall_cycles<=input_stall_cycles+1;
   if(fifo_level>fifo_high_water)fifo_high_water<=fifo_level;
  end
 end
endmodule
