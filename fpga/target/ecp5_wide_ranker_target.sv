`timescale 1ns/1ps
// Narrow-pin scan harness for resource/timing implementation only. Every
// input bit is independently controllable and every output is observable.
// A user must obey the protocol when loading vectors; not a board interface.
module ecp5_wide_ranker_target(
 input logic clock,reset_n,shift_in,scan_enable,apply_stimulus,capture_outputs,shift_out,
 output logic serial_out
);
 logic[656:0] stimulus,active;
 logic[780:0] observation;
 logic batch_valid,batch_ready;
 logic[63:0]batch_first_sequence;
 logic word_valid,word_ready,word_last,word_batch_last;
 logic[63:0]word_data;logic[7:0]word_keep;
 logic descriptor_valid,descriptor_ready,descriptor_last,descriptor_eligible;
 logic[63:0]descriptor_sequence;
 logic signed[31:0]gross_profit,fees,quantity,position,quote_age,execution_latency,
  gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight;
 logic[31:0]buy_venue,sell_venue;
 logic rank_enable,result_valid,result_ready,result_has_candidate,result_last,result_error;
 logic[63:0]result_sequence;logic[31:0]result_instrument,result_buy_venue,result_sell_venue;
 logic signed[31:0]result_score,result_net_profit,result_quantity;
 logic[63:0]frame_count,candidate_count,ranked_count,saturated_count,accepted_word_count,
  input_stall_cycles,frame_stall_cycles,result_stall_cycles;
 logic[2:0]fifo_level,fifo_high_water;
 assign {batch_valid,batch_first_sequence,word_valid,word_data,word_keep,word_last,word_batch_last,
  descriptor_valid,descriptor_sequence,descriptor_last,descriptor_eligible,
  gross_profit,fees,quantity,position,quote_age,execution_latency,
  gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight,
  buy_venue,sell_venue,rank_enable,result_ready}=active;
 assign serial_out=observation[0];
 always_ff @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin stimulus<=0;active<=0;observation<=0;end
  else begin
   if(scan_enable)stimulus<={stimulus[655:0],shift_in};
   if(apply_stimulus)active<=stimulus;
   if(capture_outputs)observation<={batch_ready,word_ready,descriptor_ready,
    result_valid,result_has_candidate,result_last,result_error,result_sequence,result_instrument,
    result_buy_venue,result_sell_venue,result_score,result_net_profit,result_quantity,
    frame_count,candidate_count,ranked_count,saturated_count,accepted_word_count,input_stall_cycles,
    frame_stall_cycles,result_stall_cycles,fifo_level,fifo_high_water};
   else if(shift_out)observation<={1'b0,observation[780:1]};
  end
 end
 wide_streaming_opportunity_ranker #(.WIDTH(32),.K(4),.FIFO_DEPTH(4)) dut(.*);
endmodule
