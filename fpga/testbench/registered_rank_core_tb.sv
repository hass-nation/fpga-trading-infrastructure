`timescale 1ns/1ps
// Direct contiguous join traffic saturates the scorer and both queue slots,
// unlike wire-limited CDC traffic. Verify rank order and exact pending credit.
module registered_rank_core_tb;
 parameter integer SPLIT_PRODUCTS=0;
 localparam integer W=32,K=4,CAP=(SPLIT_PRODUCTS?12:6)+2,N=CAP+24;
 logic clock=0,reset_n=1;
 always #5 clock=~clock;
 logic batch_valid=0,batch_ready;logic [63:0] batch_first_sequence=1;
 logic frame_valid=0,frame_ready;logic [63:0] frame_sequence;
 logic [31:0] frame_instrument=7;
 logic frame_malformed=0,frame_last,collecting;
 logic descriptor_valid=0,descriptor_ready;logic [63:0] descriptor_sequence;
 logic descriptor_last,descriptor_eligible=1;
 logic signed [W-1:0] gross_profit,fees=1,quantity=3,position=0,quote_age=0,execution_latency=0;
 logic signed [W-1:0] gross_weight=1,fee_weight=1,liquidity_weight=0,inventory_weight=0,age_weight=0,latency_weight=0;
 logic [31:0] buy_venue=1,sell_venue=2;
 logic rank_enable=0,result_valid,result_ready=0,result_has_candidate,result_last,result_error;
 logic [63:0] result_sequence;logic [31:0] result_instrument,result_buy_venue,result_sell_venue;
 logic signed [W-1:0] result_score,result_net_profit,result_quantity;
 logic [63:0] frame_count,candidate_count,ranked_count,saturated_count,frame_stall_cycles,result_stall_cycles;
 opportunity_rank_core #(.WIDTH(W),.K(K),.SPLIT_PRODUCTS(SPLIT_PRODUCTS)) dut(.*);
 integer sent=0,ranked=0,cycles=0,rank_gap=0,previous_rank=-1,peak=0;
 logic track=0,continuous=0;
 always @(posedge clock)if(reset_n&&track)begin
  cycles+=1;
  if(dut.pending!==candidate_count-ranked_count||dut.pending>CAP)$fatal(1,"in-flight conservation pending=%0d accepted=%0d ranked=%0d",dut.pending,candidate_count,ranked_count);
  if(dut.pending>peak)peak=dut.pending;
  if(frame_valid&&frame_ready)begin
   if(!descriptor_valid||!descriptor_ready||frame_sequence!==64'(sent+1))$fatal(1,"atomic join sequence");
   sent+=1;
  end
  if(dut.rank_fire)begin
   ranked+=1;
   if(dut.scored_instrument!=={32'd7,64'(ranked)}||dut.scored!==32'(ranked+99)||dut.scored_net!==32'(ranked+99)||
       dut.scored_qty!==3||dut.scored_buy!==96'd1||dut.scored_sell!==96'd2||dut.score_sat)
    $fatal(1,"rank payload order expected=%0d actual=%0d",ranked,dut.scored_instrument[63:0]);
   if(continuous&&previous_rank>=0&&cycles!=previous_rank+1)rank_gap+=1;
   previous_rank=cycles;
  end
  if(result_valid&&(candidate_count!=ranked_count||dut.pending!=0||dut.rank_queue_level!=0))
   $fatal(1,"result before drain");
 end
 task automatic start_batch;
  @(negedge clock);batch_valid=1;
  do @(posedge clock);while(!batch_ready);
  @(negedge clock);batch_valid=0;
 endtask
 task automatic drive(input integer seq,input integer last_seq,input integer bad_seq);
  frame_sequence=seq;descriptor_sequence=seq;gross_profit=seq+100;
  frame_last=seq==last_seq;descriptor_last=frame_last;
  frame_malformed=seq==bad_seq;frame_valid=1;descriptor_valid=1;
 endtask
 task automatic offer(input integer seq,input integer last_seq,input integer bad_seq);
  drive(seq,last_seq,bad_seq);
  do @(posedge clock);while(!frame_ready);
  @(negedge clock);
 endtask
 task automatic reset_all;
  #1;reset_n=0;#1;
  if(dut.rank_queue_level!==0||dut.pending!==0||result_valid||candidate_count!==0||ranked_count!==0)$fatal(1,"reset failed");
  frame_valid=0;descriptor_valid=0;batch_valid=0;track=0;rank_enable=0;result_ready=0;
  repeat(2)@(negedge clock);reset_n=1;
 endtask
 task automatic fill(input integer last_seq);
  start_batch();
  for(integer i=1;i<=CAP;i=i+1)offer(i,last_seq,0);
  drive(CAP+1,last_seq,0);
  repeat(4)begin @(posedge clock);#1;if(frame_ready||descriptor_ready||dut.pending!==CAP||dut.rank_queue_level!==2||dut.rank_fire)$fatal(1,"full backpressure or pending capacity");end
  @(negedge clock);
 endtask
 initial begin
  reset_all();
  // Full pipeline + rank queue, reset while both data and source are blocked.
  fill(N);reset_all();
  if(!batch_ready)$fatal(1,"reset must release batch");
  sent=0;ranked=0;peak=0;track=1;
  fill(N);
  // Toggling the sink must not open producer-ready until occupancy changes.
  rank_enable=1;#1;
  if(dut.pipe_ready||dut.score_ready||frame_ready||descriptor_ready)$fatal(1,"combinational sink-to-source ready path");
  rank_enable=0;#1;
  if(dut.pipe_ready||frame_ready)$fatal(1,"changing sink changed ready");
  rank_enable=1;continuous=1;
  for(integer i=CAP+1;i<=N;i=i+1)offer(i,N,0);
  frame_valid=0;descriptor_valid=0;
  wait(result_valid);@(negedge clock);
  continuous=0;
  if(sent!=N||ranked!=N||frame_count!==64'(N)||candidate_count!==64'(N)||ranked_count!==64'(N)||saturated_count!=0||peak!=CAP||rank_gap!=0)
   $fatal(1,"throughput/conservation sent=%0d ranked=%0d peak=%0d gaps=%0d",sent,ranked,peak,rank_gap);
  for(integer j=0;j<K;j=j+1)begin
   if(!result_valid||result_error||!result_has_candidate||result_sequence!==64'(N-j)||result_score!==32'(N-j+99)||result_net_profit!==result_score||result_quantity!==3||result_last!==(j==K-1))
    $fatal(1,"top-K result mismatch");
   repeat(3)begin @(posedge clock);#1;if(!result_valid||result_sequence!==64'(N-j))$fatal(1,"stalled result changed");end
   @(negedge clock);result_ready=1;@(posedge clock);@(negedge clock);result_ready=0;
  end
  if(!batch_ready)$fatal(1,"batch did not return to idle");
  // Error batch accepts good prefix then invalid last marker. It must drain
  // all already accepted scores before emitting a single empty error result.
  sent=0;ranked=0;previous_rank=-1;rank_enable=0;
  start_batch();
  for(integer i=1;i<=CAP;i=i+1)offer(i,CAP+1,0);
  offer(CAP+1,CAP+1,CAP+1);frame_valid=0;descriptor_valid=0;
  repeat(5)begin @(posedge clock);#1;if(result_valid||dut.pending!==CAP)$fatal(1,"error batch returned before drain");end
  @(negedge clock);rank_enable=1;wait(result_valid);@(negedge clock);
  if(!result_error||result_has_candidate||!result_last||frame_count!==64'(CAP+1)||candidate_count!==64'(CAP)||ranked_count!==64'(CAP)||dut.rank_queue_level!=0)
   $fatal(1,"error drain mismatch");
  $display("PASS registered core split=%0d capacity=%0d full_reset=1 error_drain=1 consecutive_ranks=%0d gaps=%0d",SPLIT_PRODUCTS,CAP,N,rank_gap);
  $finish;
 end
 initial begin #1000000;$fatal(1,"registered rank core timeout");end
endmodule
