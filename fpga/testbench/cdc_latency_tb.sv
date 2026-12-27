`timescale 1ps/1ps
// Saturated receive source, independently scheduled host descriptor producer.
// All accepted frames and ranking events are checked before printing samples.
module cdc_latency_tb;
 parameter integer SPLIT_PRODUCTS=0;
 parameter integer PARALLEL_TOPK=0;
 parameter integer CDC_DEPTH=8;
 localparam integer N=256,W=32,K=4,RANK_PERIOD=50000;
 integer rx_period=25000,profile=0;
 logic clock=0,rx_clock=0,reset_n=1;
 always #(RANK_PERIOD/2) clock=~clock;
 initial begin
  if($value$plusargs("rx_period=%d",rx_period))begin end
  if($value$plusargs("profile=%d",profile))begin end
  if(rx_period<=0||rx_period%2||profile<0||profile>1)$fatal(1,"invalid benchmark case");
  #7000;forever #(rx_period/2)rx_clock=~rx_clock;
 end
 logic batch_valid=0,batch_ready;logic [63:0] batch_first_sequence=1;
 logic rx_valid=0,rx_ready,rx_sop,rx_last,rx_batch_last;
 logic [63:0] rx_data;logic [7:0] rx_keep;
 logic descriptor_valid=0,descriptor_ready,descriptor_last,descriptor_eligible=1;
 logic [63:0] descriptor_sequence;
 logic signed [W-1:0] gross_profit,fees=1,quantity=3,position=0,quote_age=0,execution_latency=0,
  gross_weight=1,fee_weight=1,liquidity_weight=0,inventory_weight=0,age_weight=0,latency_weight=0;
 logic [31:0] buy_venue=1,sell_venue=2;
 logic rank_enable=0,result_valid,result_ready=0,result_has_candidate,result_last,result_error;
 logic [63:0] result_sequence;logic [31:0] result_instrument,result_buy_venue,result_sell_venue;
 logic signed [31:0] result_score,result_net_profit,result_quantity;
 logic [63:0] frame_count,candidate_count,ranked_count,saturated_count,accepted_word_count,
  input_stall_cycles,frame_stall_cycles,result_stall_cycles,orphan_words,recovered_packets;
 logic [2:0] fifo_level,fifo_high_water;
 cdc_streaming_opportunity_ranker #(.WIDTH(W),.K(K),.FIFO_DEPTH(4),.CDC_DEPTH(CDC_DEPTH),.SPLIT_PRODUCTS(SPLIT_PRODUCTS),.PARALLEL_TOPK(PARALLEL_TOPK)) dut(.*);
 time sop_at[1:N],end_at[1:N],join_at[1:N],rank_at[1:N];
 time batch_at,first_result_at,last_result_at;
 integer rx_words=0,rx_frames=0,joins=0,ranks=0,results=0,rx_stalls=0,rank_stalls=0,
  rank_ticks=0,desc_stalls=0;
 wire rank_fire=dut.ranker.core.rank_fire;
 always @(negedge clock) begin
  rank_enable=profile==0||(rank_ticks%180>=100);
  result_ready=profile==0||(rank_ticks%11>=7);
 end
 always @(posedge rx_clock) if(reset_n&&rx_valid)begin
  if(!rx_ready)rx_stalls=rx_stalls+1;
  else begin
   if(rx_sop)begin
    if(rx_frames>=N||rx_data!==64'(rx_frames+1)||rx_words%5!=0)$fatal(1,"RX SOP order");
    sop_at[rx_frames+1]=$time;
   end
   if(rx_last)begin
    if(rx_words%5!=4||rx_frames>=N)$fatal(1,"RX last order");
    rx_frames=rx_frames+1;end_at[rx_frames]=$time;
   end
   rx_words=rx_words+1;
  end
 end
 always @(posedge clock)if(reset_n)begin
  rank_ticks=rank_ticks+1;
  if(batch_valid&&batch_ready)batch_at=$time;
  if(descriptor_valid&&!descriptor_ready)desc_stalls=desc_stalls+1;
  if(dut.ranker.core.score_valid&&dut.ranker.core.score_ready)begin
   joins=joins+1;
   if(joins>N||dut.ranker.core.frame_sequence!==64'(joins)||descriptor_sequence!==64'(joins))$fatal(1,"join order");
   join_at[joins]=$time;
  end
  if(dut.ranker.core.score_out_valid&&!dut.ranker.core.score_out_ready)rank_stalls=rank_stalls+1;
  if(rank_fire)begin
   ranks=ranks+1;
   if(ranks>N||dut.ranker.core.scored_instrument!=={32'd7,64'(ranks)}||
      dut.ranker.core.scored!==32'(ranks+99)||dut.ranker.core.score_sat)$fatal(1,"candidate order or score");
   rank_at[ranks]=$time;
  end
  if(result_valid&&result_ready)begin
   if(results>=K||result_error||!result_has_candidate||result_last!==(results==K-1)||
    result_sequence!==64'(N-results)||result_score!==32'(N-results+99)||result_net_profit!==result_score||
    result_quantity!==32'd3||result_instrument!==32'd7||result_buy_venue!==32'd1||result_sell_venue!==32'd2)
    $fatal(1,"top-K result mismatch");
   if(results==0)first_result_at=$time;
   last_result_at=$time;results=results+1;
  end
 end
 task automatic send_frames;
  reg [319:0] padded;
  integer i,j;
  begin
   @(negedge rx_clock);
   for(i=1;i<=N;i=i+1)begin
    padded={16'b0,16'h0001,32'd7,64'd1,64'd2,64'd3,64'(i)};
    for(j=0;j<5;j=j+1)begin
     rx_valid=1;rx_data=padded[64*j+:64];rx_keep=j==4?8'h3f:8'hff;
     rx_sop=j==0;rx_last=j==4;rx_batch_last=i==N&&j==4;
     do @(posedge rx_clock);while(!rx_ready);
     @(negedge rx_clock); // no extra cycle between accepted beats
    end
   end
   rx_valid=0;
  end
 endtask
 task automatic send_descriptors;
  integer i;
  begin
   @(negedge clock);
   for(i=1;i<=N;i=i+1)begin
    if(profile==1&&i%16==1)begin descriptor_valid=0;repeat(65)@(negedge clock);end
    descriptor_valid=1;descriptor_sequence=64'(i);descriptor_last=i==N;gross_profit=i+100;
    do @(posedge clock);while(!descriptor_ready);
    @(negedge clock);
   end
   descriptor_valid=0;
  end
 endtask
 integer idx;
 initial begin
  #1000;reset_n=0;repeat(4)@(negedge clock);reset_n=1;
  wait(batch_ready&&rx_ready);@(negedge clock);batch_valid=1;
  do @(posedge clock);while(!batch_ready);@(negedge clock);batch_valid=0;
  fork send_frames();send_descriptors();join
  wait(results==K);@(negedge clock);
  if(rx_frames!=N||rx_words!=5*N||joins!=N||ranks!=N||frame_count!=N||candidate_count!=N||ranked_count!=N||
    accepted_word_count!=5*N||saturated_count!=0||fifo_level!=0||orphan_words!=0||recovered_packets!=0||!batch_ready)
   $fatal(1,"benchmark conservation failure");
  if(profile==1&&(rank_stalls==0||rx_stalls==0&&rx_period<=RANK_PERIOD))$fatal(1,"stress coverage missing");
  $display("CASE %0d %0d %0d %0d %0d",CDC_DEPTH,rx_period,RANK_PERIOD,profile,N);
  for(idx=1;idx<=N;idx=idx+1)begin
   if(!(sop_at[idx]<end_at[idx]&&end_at[idx]<join_at[idx]&&join_at[idx]<rank_at[idx]))$fatal(1,"invalid timestamps");
   $display("SAMPLE %0d %0d %0d %0d %0d",idx,sop_at[idx],end_at[idx],join_at[idx],rank_at[idx]);
  end
  $display("SUMMARY %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",batch_at,first_result_at,last_result_at,
   rx_words,rx_stalls,desc_stalls,rank_stalls,frame_stall_cycles,result_stall_cycles,fifo_high_water);
  $display("PASS latency benchmark");$finish;
 end
 initial begin #1000000000;$fatal(1,"latency benchmark timeout");end
endmodule
