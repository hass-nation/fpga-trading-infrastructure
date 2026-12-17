module top_k_selector #(
  parameter integer WIDTH=32, parameter integer ID_WIDTH=16, parameter integer K=8
) (
  input logic clock, input logic reset_n, input logic clear,
  input logic candidate_valid, output logic candidate_ready,
  input logic signed [WIDTH-1:0] candidate_score, candidate_net_profit, candidate_quantity,
  input logic [ID_WIDTH-1:0] candidate_instrument, candidate_buy_venue, candidate_sell_venue,
  output logic [$clog2(K+1)-1:0] result_count,
  input logic [$clog2(K)-1:0] result_index,
  output logic result_valid, output logic signed [WIDTH-1:0] result_score,
  output logic signed [WIDTH-1:0] result_net_profit, result_quantity,
  output logic [ID_WIDTH-1:0] result_instrument, result_buy_venue, result_sell_venue,
  output logic [63:0] accepted_count, output logic [63:0] discarded_count
);
  logic signed [WIDTH-1:0] scores[0:K-1], nets[0:K-1], quantities[0:K-1];
  logic [ID_WIDTH-1:0] instruments[0:K-1], buys[0:K-1], sells[0:K-1];
  integer count, insert_at, i;
  function automatic logic better(
    input logic signed [WIDTH-1:0] as,an,aq, input logic [ID_WIDTH-1:0] ai,ab,av,
    input logic signed [WIDTH-1:0] bs,bn,bq, input logic [ID_WIDTH-1:0] bi,bb,bv);
    begin
      if(as!=bs) better=as>bs; else if(an!=bn) better=an>bn; else if(aq!=bq) better=aq>bq;
      else if(ab!=bb) better=ab<bb; else if(av!=bv) better=av<bv; else better=ai<bi;
    end
  endfunction
  assign candidate_ready=1'b1;
  always_comb begin
    result_count=count;
    result_valid=(result_index<count);
    result_score='0;result_net_profit='0;result_quantity='0;result_instrument='0;result_buy_venue='0;result_sell_venue='0;
    if(result_index<count) begin result_score=scores[result_index];result_net_profit=nets[result_index];result_quantity=quantities[result_index];result_instrument=instruments[result_index];result_buy_venue=buys[result_index];result_sell_venue=sells[result_index];end
  end
  always_ff @(posedge clock or negedge reset_n) begin
    if(!reset_n) begin count=0;accepted_count<=0;discarded_count<=0; end
    else if(clear) begin count=0;accepted_count<=0;discarded_count<=0; end
    else if(candidate_valid) begin
      accepted_count<=accepted_count+1;insert_at=count;
      for(i=0;i<K;i=i+1) if((i<count)&&better(candidate_score,candidate_net_profit,candidate_quantity,candidate_instrument,candidate_buy_venue,candidate_sell_venue,scores[i],nets[i],quantities[i],instruments[i],buys[i],sells[i])&&(insert_at==count)) insert_at=i;
      if(insert_at<K) begin
        for(i=K-1;i>0;i=i-1) if((i>insert_at)&&(i<=count)) begin scores[i]<=scores[i-1];nets[i]<=nets[i-1];quantities[i]<=quantities[i-1];instruments[i]<=instruments[i-1];buys[i]<=buys[i-1];sells[i]<=sells[i-1];end
        scores[insert_at]<=candidate_score;nets[insert_at]<=candidate_net_profit;quantities[insert_at]<=candidate_quantity;instruments[insert_at]<=candidate_instrument;buys[insert_at]<=candidate_buy_venue;sells[insert_at]<=candidate_sell_venue;
        if(count<K) count=count+1; else discarded_count<=discarded_count+1;
      end else discarded_count<=discarded_count+1;
    end
  end
endmodule
