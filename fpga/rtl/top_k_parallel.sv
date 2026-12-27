`timescale 1ns/1ps
// Compare fixed-size groups in parallel. The most significant differing
// group decides. This avoids a single carry chain over a very wide key.
module top_k_key_compare #(
 parameter integer KEY_WIDTH=384, CHUNK=16
)(
 input logic [KEY_WIDTH-1:0] a,b,
 output logic greater
);
 localparam integer GROUPS=(KEY_WIDTH+CHUNK-1)/CHUNK;
 localparam integer PAD=GROUPS*CHUNK-KEY_WIDTH;
 wire [GROUPS*CHUNK-1:0] ap={{PAD{1'b0}},a}, bp={{PAD{1'b0}},b};
 wire [GROUPS-1:0] eq,gt,decisive;
 for(genvar j=0;j<GROUPS;j=j+1)begin : group_cmp
  assign eq[j]=ap[j*CHUNK+:CHUNK]==bp[j*CHUNK+:CHUNK];
  assign gt[j]=ap[j*CHUNK+:CHUNK]>bp[j*CHUNK+:CHUNK];
  if(j==GROUPS-1)assign decisive[j]=gt[j];
  else assign decisive[j]=gt[j]&&(&eq[GROUPS-1:j+1]);
 end
 assign greater=|decisive;
endmodule

// Exact lexicographic top-K with a single transaction per clock. Occupied
// slots form a sorted prefix. Per-slot decisions avoid a global insert index.
// Supports K>=1, WIDTH>=2, ID_WIDTH>=1, CHUNK>=1.
// The standalone name is useful for direct A/B tests. For an integrated
// ranker build, replace the legacy source with this file and define
// FPGA_PARALLEL_TOPK: the identical public module ABI is then selected
// without perturbing the default elaboration or duplicating the rank core.
`ifdef FPGA_PARALLEL_TOPK
`define FPGA_TOPK_MODULE top_k_selector
`else
`define FPGA_TOPK_MODULE top_k_parallel
`endif
module `FPGA_TOPK_MODULE #(
 parameter integer WIDTH=32, ID_WIDTH=16, K=8, CHUNK=16,
 parameter integer INDEX_WIDTH=K<=1?1:$clog2(K)
)(
 input logic clock,reset_n,clear,
 input logic candidate_valid,output logic candidate_ready,
 input logic signed [WIDTH-1:0] candidate_score,candidate_net_profit,candidate_quantity,
 input logic [ID_WIDTH-1:0] candidate_instrument,candidate_buy_venue,candidate_sell_venue,
 output logic [$clog2(K+1)-1:0] result_count,
 input logic [INDEX_WIDTH-1:0] result_index,
 output logic result_valid,
 output logic signed [WIDTH-1:0] result_score,result_net_profit,result_quantity,
 output logic [ID_WIDTH-1:0] result_instrument,result_buy_venue,result_sell_venue,
 output logic [63:0] accepted_count,discarded_count
);
 localparam integer P=3*WIDTH+3*ID_WIDTH;
 localparam logic [WIDTH-1:0] SIGN={1'b1,{(WIDTH-1){1'b0}}};
 logic [P-1:0] slots[0:K-1];
 logic [K-1:0] occupied;
 wire [K-1:0] eligible;
 wire [P-1:0] key={candidate_score^SIGN,candidate_net_profit^SIGN,candidate_quantity^SIGN,
                   ~candidate_buy_venue,~candidate_sell_venue,~candidate_instrument};
 logic [WIDTH-1:0] score_key,net_key,qty_key;
 logic [ID_WIDTH-1:0] buy_key,sell_key,instrument_key;
 assign candidate_ready=1'b1;
 // Unsigned lexicographic greater-than on normalized keys is equivalent to
 // signed descending score/net/quantity and unsigned ascending buy/sell/ID.
 // The strict comparison inserts after equal prior records.
 for(genvar i=0;i<K;i=i+1)begin : local_slot
  wire outranks;
  top_k_key_compare #(.KEY_WIDTH(P),.CHUNK(CHUNK)) cmp(.a(key),.b(slots[i]),.greater(outranks));
  assign eligible[i]=!occupied[i]||outranks;
  if(i==0)begin : first
   always_ff @(posedge clock)if(reset_n&&!clear&&candidate_valid&&eligible[i])slots[i]<=key;
   always_ff @(posedge clock or negedge reset_n)
    if(!reset_n)occupied[i]<=0;else if(clear)occupied[i]<=0;else if(candidate_valid)occupied[i]<=1;
  end else begin : following
   // Sorted-prefix invariant makes eligible a suffix. The boundary slot
   // captures the new key; later slots capture only their old predecessor.
   // Empty predecessors never create phantom valid entries.
   always_ff @(posedge clock)if(reset_n&&!clear&&candidate_valid)begin
    if(eligible[i]&&!eligible[i-1])slots[i]<=key;
    else if(eligible[i-1]&&occupied[i-1])slots[i]<=slots[i-1];
   end
   always_ff @(posedge clock or negedge reset_n)
    if(!reset_n)occupied[i]<=0;else if(clear)occupied[i]<=0;else if(candidate_valid&&occupied[i-1])occupied[i]<=1;
  end
 end
 always_ff @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin result_count<=0;accepted_count<=0;discarded_count<=0;end
  else if(clear)begin result_count<=0;accepted_count<=0;discarded_count<=0;end
  else if(candidate_valid)begin
   accepted_count<=accepted_count+1;
   // Historical telemetry counts every candidate once full (whether
   // rejected or displacing the previous worst), not just rejected ones.
   if(occupied[K-1])discarded_count<=discarded_count+1;
   else result_count<=result_count+1'b1;
  end
 end
 always_comb begin
  result_valid=0;score_key=SIGN;net_key=SIGN;qty_key=SIGN;
  buy_key='1;sell_key='1;instrument_key='1;
  if(result_index<K)begin
   if(occupied[result_index])begin
    result_valid=1;
    {score_key,net_key,qty_key,buy_key,sell_key,instrument_key}=slots[result_index];
   end
  end
  result_score=score_key^SIGN;result_net_profit=net_key^SIGN;result_quantity=qty_key^SIGN;
  result_buy_venue=~buy_key;result_sell_venue=~sell_key;result_instrument=~instrument_key;
 end
endmodule

`undef FPGA_TOPK_MODULE
