`timescale 1ns/1ps
// Timing-only harness. RX and rank each load/capture using THEIR OWN clock.
// No transfer of scan data, scan enables or observations between domains.
// External control pins must be synchronous to their named domain; not a board ABI.
module ecp5_cdc_ranker_target #(parameter integer OPTIMIZED_SCORE=1, SPLIT_PRODUCTS=0, PARALLEL_TOPK=0)(
 input logic clock,rx_clock,reset_n,
 input logic rank_shift_in,rank_scan_enable,rank_apply,rank_capture,rank_shift_out,
 input logic rx_shift_in,rx_scan_enable,rx_apply,rx_capture,
 output logic rank_serial_out,rx_ready_observation
);
 logic rank_scan_reset_n,rx_scan_reset_n;
 cdc_reset_sync rank_scan_reset(.clock,.async_reset_n(reset_n),.reset_n(rank_scan_reset_n));
 cdc_reset_sync rx_scan_reset(.clock(rx_clock),.async_reset_n(reset_n),.reset_n(rx_scan_reset_n));
 logic [581:0] rank_stimulus,rank_active;
 logic [75:0] rx_stimulus,rx_active;
 logic [907:0] rank_observation;
 logic batch_valid,batch_ready;logic [63:0] batch_first_sequence;
 logic rx_valid,rx_ready,rx_sop,rx_last,rx_batch_last;
 logic [63:0] rx_data;logic [7:0] rx_keep;
 logic descriptor_valid,descriptor_ready,descriptor_last,descriptor_eligible;
 logic [63:0] descriptor_sequence;
 logic signed [31:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
  gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight;
 logic [31:0] buy_venue,sell_venue;
 logic rank_enable,result_valid,result_ready,result_has_candidate,result_last,result_error;
 logic [63:0] result_sequence;logic [31:0] result_instrument,result_buy_venue,result_sell_venue;
 logic signed [31:0] result_score,result_net_profit,result_quantity;
 logic [63:0] frame_count,candidate_count,ranked_count,saturated_count,accepted_word_count,
  input_stall_cycles,frame_stall_cycles,result_stall_cycles,orphan_words,recovered_packets;
 logic [2:0] fifo_level,fifo_high_water;
 assign {batch_valid,batch_first_sequence,descriptor_valid,descriptor_sequence,descriptor_last,descriptor_eligible,
  gross_profit,fees,quantity,position,quote_age,execution_latency,gross_weight,fee_weight,liquidity_weight,
  inventory_weight,age_weight,latency_weight,buy_venue,sell_venue,rank_enable,result_ready}=rank_active;
 assign {rx_valid,rx_data,rx_keep,rx_sop,rx_last,rx_batch_last}=rx_active;
 assign rank_serial_out=rank_observation[0];
 always_ff @(posedge rx_clock or negedge rx_scan_reset_n) begin
  if(!rx_scan_reset_n)begin rx_stimulus<=0;rx_active<=0;rx_ready_observation<=0;end
  else begin
   if(rx_scan_enable)rx_stimulus<={rx_stimulus[74:0],rx_shift_in};
   if(rx_apply)rx_active<=rx_stimulus;
   if(rx_capture)rx_ready_observation<=rx_ready;
  end
 end
 always_ff @(posedge clock or negedge rank_scan_reset_n) begin
  if(!rank_scan_reset_n)begin rank_stimulus<=0;rank_active<=0;rank_observation<=0;end
  else begin
   if(rank_scan_enable)rank_stimulus<={rank_stimulus[580:0],rank_shift_in};
   if(rank_apply)rank_active<=rank_stimulus;
   if(rank_capture)rank_observation<={batch_ready,descriptor_ready,result_valid,result_has_candidate,
    result_last,result_error,result_sequence,result_instrument,result_buy_venue,result_sell_venue,
    result_score,result_net_profit,result_quantity,frame_count,candidate_count,ranked_count,saturated_count,
    accepted_word_count,input_stall_cycles,frame_stall_cycles,result_stall_cycles,fifo_level,fifo_high_water,
    orphan_words,recovered_packets};
   else if(rank_shift_out)rank_observation<={1'b0,rank_observation[907:1]};
  end
 end
 cdc_streaming_opportunity_ranker #(.WIDTH(32),.K(4),.FIFO_DEPTH(4),.CDC_DEPTH(8),.OPTIMIZED_SCORE(OPTIMIZED_SCORE),.SPLIT_PRODUCTS(SPLIT_PRODUCTS),.PARALLEL_TOPK(PARALLEL_TOPK)) dut(.*);
endmodule
