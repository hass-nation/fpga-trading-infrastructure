`timescale 1ns/1ps
module cdc_streaming_opportunity_ranker #(
 parameter integer WIDTH=32,K=4,FIFO_DEPTH=4,CDC_DEPTH=8,OPTIMIZED_SCORE=1, SPLIT_PRODUCTS=0, PARALLEL_TOPK=0
)(
 input logic clock,rx_clock,reset_n,
 input logic batch_valid,output logic batch_ready,input logic [63:0] batch_first_sequence,
 input logic rx_valid,output logic rx_ready,input logic [63:0] rx_data,
 input logic [7:0] rx_keep,input logic rx_sop,rx_last,rx_batch_last,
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
 output logic [$clog2(FIFO_DEPTH+1)-1:0] fifo_level,fifo_high_water,
 output logic [63:0] orphan_words,recovered_packets
);
 // Only rx_* ports belong to the receive domain. All other public
 // handshakes and counters belong to clock. Reset flushes both domains.
 logic rx_reset_n,rank_reset_n,rank_batch_ready;
 assign batch_ready=rank_reset_n&&rank_batch_ready;
 logic cross_valid,cross_ready;
 logic [74:0] cross_payload;
 logic word_valid,word_ready,word_last,word_batch_last;
 logic [63:0] word_data;
 logic [7:0] word_keep;
 cdc_reset_sync rx_reset(.clock(rx_clock),.async_reset_n(reset_n),.reset_n(rx_reset_n));
 cdc_reset_sync rank_reset(.clock(clock),.async_reset_n(reset_n),.reset_n(rank_reset_n));
 async_stream_fifo #(.WIDTH(75),.DEPTH(CDC_DEPTH)) crossing(
  .wr_clock(rx_clock),.wr_reset_n(rx_reset_n),.in_valid(rx_valid),.in_ready(rx_ready),
  .in_data({rx_sop,rx_batch_last,rx_last,rx_keep,rx_data}),
  .rd_clock(clock),.rd_reset_n(rank_reset_n),.out_valid(cross_valid),.out_ready(cross_ready),.out_data(cross_payload));
 packet_resynchronizer framer(
  .clock,.reset_n(rank_reset_n),.in_valid(cross_valid),.in_ready(cross_ready),
  .in_data(cross_payload[63:0]),.in_keep(cross_payload[71:64]),.in_last(cross_payload[72]),
  .in_batch_last(cross_payload[73]),.in_sop(cross_payload[74]),
  .out_valid(word_valid),.out_ready(word_ready),.out_data(word_data),.out_keep(word_keep),
  .out_last(word_last),.out_batch_last(word_batch_last),.orphan_words,.recovered_packets);
 wide_streaming_opportunity_ranker #(.WIDTH(WIDTH),.K(K),.FIFO_DEPTH(FIFO_DEPTH),.OPTIMIZED_SCORE(OPTIMIZED_SCORE),.SPLIT_PRODUCTS(SPLIT_PRODUCTS),.PARALLEL_TOPK(PARALLEL_TOPK)) ranker(
  .reset_n(rank_reset_n),.batch_ready(rank_batch_ready),.batch_valid(batch_valid&&rank_reset_n),.*);
endmodule
