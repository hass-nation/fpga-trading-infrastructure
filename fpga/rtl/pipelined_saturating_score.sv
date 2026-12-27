`timescale 1ns/1ps
module pipelined_saturating_score #(
  parameter integer WIDTH = 32,
  parameter integer ID_WIDTH = 16,
  // Constant 0 retains the previous arithmetic for cycle-accurate A/B tests.
  parameter integer OPTIMIZED = 1
) (
  input logic clock, input logic reset_n,
  input logic input_valid, output logic input_ready,
  input logic signed [WIDTH-1:0] gross_profit, fees, quantity, position, quote_age, execution_latency,
  input logic signed [WIDTH-1:0] gross_weight, fee_weight, liquidity_weight,
  input logic signed [WIDTH-1:0] inventory_weight, age_weight, latency_weight,
  input logic [ID_WIDTH-1:0] instrument_id, buy_venue_id, sell_venue_id,
  output logic output_valid, input logic output_ready,
  output logic signed [WIDTH-1:0] score, output_gross_profit, output_fees, output_quantity,
  output logic [ID_WIDTH-1:0] output_instrument_id, output_buy_venue_id, output_sell_venue_id,
  output logic saturated,
  output logic [63:0] cycle_count, accepted_count, emitted_count, stall_cycle_count, saturation_count
);
  function automatic logic signed [WIDTH:0] sat_add(input logic signed [WIDTH-1:0] a,input logic signed [WIDTH-1:0] b);
    logic signed [WIDTH:0] extended; logic signed [WIDTH-1:0] maximum,minimum;
    begin maximum={1'b0,{(WIDTH-1){1'b1}}};minimum={1'b1,{(WIDTH-1){1'b0}}};extended={a[WIDTH-1],a}+{b[WIDTH-1],b};
      // A signed W+1-bit result fits W iff its two most-significant bits agree.
      if(OPTIMIZED) begin
        if(extended[WIDTH]!=extended[WIDTH-1])sat_add={1'b1,extended[WIDTH]?minimum:maximum};
        else sat_add={1'b0,extended[WIDTH-1:0]};
      end else begin
        if(extended>$signed({1'b0,maximum}))sat_add={1'b1,maximum};else if(extended<$signed({1'b1,minimum}))sat_add={1'b1,minimum};else sat_add={1'b0,extended[WIDTH-1:0]};
      end
    end
  endfunction
  function automatic logic signed [WIDTH:0] sat_sub(input logic signed [WIDTH-1:0] a,input logic signed [WIDTH-1:0] b);
    logic signed [WIDTH:0] extended; logic signed [WIDTH-1:0] maximum,minimum;
    begin maximum={1'b0,{(WIDTH-1){1'b1}}};minimum={1'b1,{(WIDTH-1){1'b0}}};extended={a[WIDTH-1],a}-{b[WIDTH-1],b};
      // A signed W+1-bit result fits W iff its two most-significant bits agree.
      if(OPTIMIZED) begin
        if(extended[WIDTH]!=extended[WIDTH-1])sat_sub={1'b1,extended[WIDTH]?minimum:maximum};
        else sat_sub={1'b0,extended[WIDTH-1:0]};
      end else begin
        if(extended>$signed({1'b0,maximum}))sat_sub={1'b1,maximum};else if(extended<$signed({1'b1,minimum}))sat_sub={1'b1,minimum};else sat_sub={1'b0,extended[WIDTH-1:0]};
      end
    end
  endfunction
  function automatic logic signed [WIDTH:0] sat_mul(input logic signed [WIDTH-1:0] a,input logic signed [WIDTH-1:0] b);
    logic signed [(2*WIDTH)-1:0] product,maximum_extended,minimum_extended;logic signed [WIDTH-1:0] maximum,minimum;
    begin maximum={1'b0,{(WIDTH-1){1'b1}}};minimum={1'b1,{(WIDTH-1){1'b0}}};product=a*b;maximum_extended={{WIDTH{1'b0}},maximum};minimum_extended={{WIDTH{1'b1}},minimum};
      // Fit iff the full product is a sign extension of its low W bits.
      // Avoid two wide signed magnitude comparisons and select saturation
      // direction using the full product sign, never the truncated sign.
      if(OPTIMIZED) begin
        if(product[2*WIDTH-1:WIDTH-1]!={(WIDTH+1){product[WIDTH-1]}})
          sat_mul={1'b1,product[2*WIDTH-1]?minimum:maximum};
        else sat_mul={1'b0,product[WIDTH-1:0]};
      end else begin
        if(product>maximum_extended)sat_mul={1'b1,maximum};else if(product<minimum_extended)sat_mul={1'b1,minimum};else sat_mul={1'b0,product[WIDTH-1:0]};
      end
    end
  endfunction

  function automatic logic signed [WIDTH-1:0] clipped_abs(input logic signed [WIDTH-1:0] value);
    // MIN maps to MAX, as in the CPU oracle. This clamp alone does not set
    // the arithmetic saturation flag; only subsequent sat operations do.
    clipped_abs=value[WIDTH-1]?(value=={1'b1,{(WIDTH-1){1'b0}}}?{1'b0,{(WIDTH-1){1'b1}}}:-value):value;
  endfunction

  logic [5:0] valid, ready;
  logic signed [WIDTH-1:0] s0_gross,s0_fees,s0_quantity,s0_position,s0_age,s0_latency,s0_wg,s0_wf,s0_wq,s0_wp,s0_wa,s0_wl;
  logic signed [WIDTH-1:0] s1_gross_term,s1_fee_term,s1_liquidity_term,s1_exposure,s1_wp,s1_age,s1_wa,s1_latency,s1_wl;
  logic signed [WIDTH-1:0] s2_base,s2_inventory_term,s2_age,s2_wa,s2_latency,s2_wl;
  logic signed [WIDTH-1:0] s3_after_inventory,s3_age_term,s3_latency_term;
  logic signed [WIDTH-1:0] s4_after_age,s4_latency_term,s5_score;
  logic s1_sat,s2_sat,s3_sat,s4_sat,s5_sat;
  logic signed [WIDTH-1:0] gross_pipe[0:5],fees_pipe[0:5],quantity_pipe[0:5];
  logic [ID_WIDTH-1:0] instrument_pipe[0:5],buy_pipe[0:5],sell_pipe[0:5];
  logic signed [WIDTH:0] r0,r1,r2,r3;
  logic signed [WIDTH-1:0] absolute_position;

  assign ready[5]=~valid[5]|output_ready;
  assign ready[4]=~valid[4]|ready[5];assign ready[3]=~valid[3]|ready[4];assign ready[2]=~valid[2]|ready[3];
  assign ready[1]=~valid[1]|ready[2];assign ready[0]=~valid[0]|ready[1];
  assign input_ready=ready[0];assign output_valid=valid[5];
  assign score=s5_score;assign saturated=s5_sat;
  assign output_gross_profit=gross_pipe[5];assign output_fees=fees_pipe[5];assign output_quantity=quantity_pipe[5];
  assign output_instrument_id=instrument_pipe[5];assign output_buy_venue_id=buy_pipe[5];assign output_sell_venue_id=sell_pipe[5];

  // Retiming only: stage 0 captures clipped absolute position rather than
  // raw position. Stage 1 no longer composes abs, multiply and clamp.
  assign absolute_position=OPTIMIZED?s0_position:clipped_abs(s0_position);

  always_ff @(posedge clock or negedge reset_n) begin
    if(!reset_n) begin
      valid<='0;cycle_count<=0;accepted_count<=0;emitted_count<=0;stall_cycle_count<=0;saturation_count<=0;
    end else begin
      cycle_count<=cycle_count+1;
      if(input_valid&&input_ready)accepted_count<=accepted_count+1;
      if(output_valid&&output_ready)emitted_count<=emitted_count+1;
      if(output_valid&&!output_ready)stall_cycle_count<=stall_cycle_count+1;

      if(ready[0])begin
        valid[0]<=input_valid;
        if(input_valid)begin
          s0_gross<=gross_profit;s0_fees<=fees;s0_quantity<=quantity;s0_position<=OPTIMIZED?clipped_abs(position):position;s0_age<=quote_age;s0_latency<=execution_latency;
          s0_wg<=gross_weight;s0_wf<=fee_weight;s0_wq<=liquidity_weight;s0_wp<=inventory_weight;s0_wa<=age_weight;s0_wl<=latency_weight;
          gross_pipe[0]<=gross_profit;fees_pipe[0]<=fees;quantity_pipe[0]<=quantity;instrument_pipe[0]<=instrument_id;buy_pipe[0]<=buy_venue_id;sell_pipe[0]<=sell_venue_id;
        end
      end
      if(ready[1])begin
        valid[1]<=valid[0];
        if(valid[0])begin
          r0=sat_mul(s0_gross,s0_wg);r1=sat_mul(s0_fees,s0_wf);r2=sat_mul(s0_quantity,s0_wq);r3=sat_mul(absolute_position,s0_quantity);
          s1_gross_term<=r0[WIDTH-1:0];s1_fee_term<=r1[WIDTH-1:0];s1_liquidity_term<=r2[WIDTH-1:0];s1_exposure<=r3[WIDTH-1:0];
          s1_sat<=r0[WIDTH]|r1[WIDTH]|r2[WIDTH]|r3[WIDTH];s1_wp<=s0_wp;s1_age<=s0_age;s1_wa<=s0_wa;s1_latency<=s0_latency;s1_wl<=s0_wl;
          gross_pipe[1]<=gross_pipe[0];fees_pipe[1]<=fees_pipe[0];quantity_pipe[1]<=quantity_pipe[0];instrument_pipe[1]<=instrument_pipe[0];buy_pipe[1]<=buy_pipe[0];sell_pipe[1]<=sell_pipe[0];
        end
      end
      if(ready[2])begin
        valid[2]<=valid[1];
        if(valid[1])begin
          r0=sat_sub(s1_gross_term,s1_fee_term);r1=sat_add(r0[WIDTH-1:0],s1_liquidity_term);r2=sat_mul(s1_exposure,s1_wp);
          s2_base<=r1[WIDTH-1:0];s2_inventory_term<=r2[WIDTH-1:0];s2_sat<=s1_sat|r0[WIDTH]|r1[WIDTH]|r2[WIDTH];
          s2_age<=s1_age;s2_wa<=s1_wa;s2_latency<=s1_latency;s2_wl<=s1_wl;
          gross_pipe[2]<=gross_pipe[1];fees_pipe[2]<=fees_pipe[1];quantity_pipe[2]<=quantity_pipe[1];instrument_pipe[2]<=instrument_pipe[1];buy_pipe[2]<=buy_pipe[1];sell_pipe[2]<=sell_pipe[1];
        end
      end
      if(ready[3])begin
        valid[3]<=valid[2];
        if(valid[2])begin
          r0=sat_sub(s2_base,s2_inventory_term);r1=sat_mul(s2_age,s2_wa);r2=sat_mul(s2_latency,s2_wl);
          s3_after_inventory<=r0[WIDTH-1:0];s3_age_term<=r1[WIDTH-1:0];s3_latency_term<=r2[WIDTH-1:0];s3_sat<=s2_sat|r0[WIDTH]|r1[WIDTH]|r2[WIDTH];
          gross_pipe[3]<=gross_pipe[2];fees_pipe[3]<=fees_pipe[2];quantity_pipe[3]<=quantity_pipe[2];instrument_pipe[3]<=instrument_pipe[2];buy_pipe[3]<=buy_pipe[2];sell_pipe[3]<=sell_pipe[2];
        end
      end
      if(ready[4])begin
        valid[4]<=valid[3];
        if(valid[3])begin
          r0=sat_sub(s3_after_inventory,s3_age_term);s4_after_age<=r0[WIDTH-1:0];s4_latency_term<=s3_latency_term;s4_sat<=s3_sat|r0[WIDTH];
          gross_pipe[4]<=gross_pipe[3];fees_pipe[4]<=fees_pipe[3];quantity_pipe[4]<=quantity_pipe[3];instrument_pipe[4]<=instrument_pipe[3];buy_pipe[4]<=buy_pipe[3];sell_pipe[4]<=sell_pipe[3];
        end
      end
      if(ready[5])begin
        valid[5]<=valid[4];
        if(valid[4])begin
          r0=sat_sub(s4_after_age,s4_latency_term);s5_score<=r0[WIDTH-1:0];s5_sat<=s4_sat|r0[WIDTH];
          gross_pipe[5]<=gross_pipe[4];fees_pipe[5]<=fees_pipe[4];quantity_pipe[5]<=quantity_pipe[4];instrument_pipe[5]<=instrument_pipe[4];buy_pipe[5]<=buy_pipe[4];sell_pipe[5]<=sell_pipe[4];
          if(s4_sat|r0[WIDTH])saturation_count<=saturation_count+1;
        end
      end
    end
  end
endmodule

// Exact signed multiplication with DSP-friendly registered partial products.
// Each enable is the acceptance of a DIFFERENT elastic pipeline boundary.
// No reset on datapath registers: enclosing valid bits qualify every value.
module score_split_product #(parameter integer W=32)(
 input logic clock, partial_enable, cross_enable, combine_enable,
 input logic signed [W-1:0] a,b,
 output logic signed [2*W-1:0] product
);
 localparam integer LO=W/2, HI=W-LO;
 logic signed [LO:0] al,bl;
 logic signed [HI-1:0] ah,bh;
 assign al={1'b0,a[LO-1:0]}; assign bl={1'b0,b[LO-1:0]};
 assign ah=a[W-1:LO]; assign bh=b[W-1:LO];
 logic signed [2*LO+1:0] ll;
 logic signed [W:0] lh,hl;
 logic signed [2*HI-1:0] hh;
 logic signed [W+1:0] cross_sum;
 logic signed [2*W-1:0] outer, cross_extended;
 assign cross_extended=cross_sum;
 always_ff @(posedge clock) begin
  if(partial_enable) begin
   ll<=al*bl; lh<=al*bh; hl<=ah*bl; hh<=ah*bh;
  end
  if(cross_enable) begin
   cross_sum<=$signed(lh)+$signed(hl);
   // ll is nonnegative and fits 2*LO bits, so these fields never overlap.
   outer<={hh,ll[2*LO-1:0]};
  end
  if(combine_enable) product<=outer+(cross_extended<<<LO);
 end
endmodule

// Throughput-oriented alternative. Same arithmetic and streaming contract,
// twelve registered stages instead of six. WIDTH >= 2.
module dsp_pipelined_saturating_score #(
 parameter integer WIDTH=32, ID_WIDTH=16
)(
 input logic clock, reset_n,
 input logic input_valid, output logic input_ready,
 input logic signed [WIDTH-1:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
 input logic signed [WIDTH-1:0] gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight,
 input logic [ID_WIDTH-1:0] instrument_id,buy_venue_id,sell_venue_id,
 output logic output_valid,input logic output_ready,
 output logic signed [WIDTH-1:0] score,output_gross_profit,output_fees,output_quantity,
 output logic [ID_WIDTH-1:0] output_instrument_id,output_buy_venue_id,output_sell_venue_id,
 output logic saturated,
 output logic [63:0] cycle_count,accepted_count,emitted_count,stall_cycle_count,saturation_count
);
 localparam integer W=WIDTH, STAGES=12, META=3*W+3*ID_WIDTH;
 localparam logic signed [W-1:0] MIN={1'b1,{(W-1){1'b0}}}, MAX={1'b0,{(W-1){1'b1}}};
 logic [STAGES-1:0] valid,ready,advance;
 logic [META-1:0] metadata[0:STAGES-1];
 logic signed [W-1:0] lhs[0:5],rhs[0:5];
 logic signed [2*W-1:0] products[0:5],inventory_product;
 logic [W:0] clamped[0:5],inv_clamped;
 logic signed [W-1:0] wp[0:3], exposure, inventory_weight_s4;
 logic signed [W-1:0] age[4:9],lat[4:10],liq[4:5],base[5:11],inventory_s8;
 logic signed [W-1:0] gross_s4,fee_s4;
 logic sticky[4:11];
 logic [W:0] gross_minus_fee,plus_liq,minus_inv,minus_age,minus_lat;
 function automatic logic [W:0] clamp_product(input logic signed [2*W-1:0] v);
  if(v[2*W-1:W-1]!={(W+1){v[W-1]}}) clamp_product={1'b1,v[2*W-1]?MIN:MAX};
  else clamp_product={1'b0,v[W-1:0]};
 endfunction
 function automatic logic [W:0] clamp_sum(input logic signed [W:0] v);
  if(v[W]!=v[W-1])clamp_sum={1'b1,v[W]?MIN:MAX};
  else clamp_sum={1'b0,v[W-1:0]};
 endfunction
 function automatic logic signed [W-1:0] abs_position(input logic signed [W-1:0] v);
  abs_position=v==MIN?MAX:(v[W-1]?-v:v);
 endfunction
 assign ready[STAGES-1]=!valid[STAGES-1]||output_ready;
 assign advance[0]=ready[0]&&input_valid;
 for(genvar i=0;i<STAGES-1;i=i+1)begin:elastic
  assign ready[i]=!valid[i]||ready[i+1];
  assign advance[i+1]=ready[i+1]&&valid[i];
 end
 assign input_ready=ready[0]; assign output_valid=valid[11];
 assign {output_gross_profit,output_fees,output_quantity,output_instrument_id,output_buy_venue_id,output_sell_venue_id}=metadata[11];
 assign score=base[11];assign saturated=sticky[11];
 for(genvar i=0;i<6;i=i+1)begin:terms
  score_split_product #(.W(W)) multiply(.clock,.partial_enable(advance[1]),.cross_enable(advance[2]),.combine_enable(advance[3]),.a(lhs[i]),.b(rhs[i]),.product(products[i]));
  assign clamped[i]=clamp_product(products[i]);
 end
 score_split_product #(.W(W)) inventory(.clock,.partial_enable(advance[5]),.cross_enable(advance[6]),.combine_enable(advance[7]),.a(exposure),.b(inventory_weight_s4),.product(inventory_product));
 assign inv_clamped=clamp_product(inventory_product);
 assign gross_minus_fee=clamp_sum({gross_s4[W-1],gross_s4}-{fee_s4[W-1],fee_s4});
 assign plus_liq=clamp_sum({base[5][W-1],base[5]}+{liq[5][W-1],liq[5]});
 assign minus_inv=clamp_sum({base[8][W-1],base[8]}-{inventory_s8[W-1],inventory_s8});
 assign minus_age=clamp_sum({base[9][W-1],base[9]}-{age[9][W-1],age[9]});
 assign minus_lat=clamp_sum({base[10][W-1],base[10]}-{lat[10][W-1],lat[10]});
 always_ff @(posedge clock or negedge reset_n) begin
  if(!reset_n)begin
   valid<='0; cycle_count<=0;accepted_count<=0;emitted_count<=0;stall_cycle_count<=0;saturation_count<=0;
  end else begin
   cycle_count<=cycle_count+1;
   if(advance[0])accepted_count<=accepted_count+1;
   if(output_valid&&output_ready)emitted_count<=emitted_count+1;
   if(output_valid&&!output_ready)stall_cycle_count<=stall_cycle_count+1;
   if(advance[11]&&(sticky[10]||minus_lat[W]))saturation_count<=saturation_count+1;
   if(ready[0])valid[0]<=input_valid;
   for(integer i=1;i<STAGES;i=i+1)if(ready[i])valid[i]<=valid[i-1];
  end
 end
 always_ff @(posedge clock)begin
  if(advance[0])begin
   metadata[0]<={gross_profit,fees,quantity,instrument_id,buy_venue_id,sell_venue_id};
   lhs[0]<=gross_profit;rhs[0]<=gross_weight;
   lhs[1]<=fees;rhs[1]<=fee_weight;
   lhs[2]<=quantity;rhs[2]<=liquidity_weight;
   lhs[3]<=abs_position(position);rhs[3]<=quantity;
   lhs[4]<=quote_age;rhs[4]<=age_weight;
   lhs[5]<=execution_latency;rhs[5]<=latency_weight;
   wp[0]<=inventory_weight;
  end
  for(integer i=1;i<STAGES;i=i+1)if(advance[i])metadata[i]<=metadata[i-1];
  for(integer i=1;i<4;i=i+1)if(advance[i])wp[i]<=wp[i-1];
  if(advance[4])begin
   gross_s4<=clamped[0][W-1:0];fee_s4<=clamped[1][W-1:0];
   liq[4]<=clamped[2][W-1:0];exposure<=clamped[3][W-1:0];
   age[4]<=clamped[4][W-1:0];lat[4]<=clamped[5][W-1:0];
   inventory_weight_s4<=wp[3];
   sticky[4]<=clamped[0][W]|clamped[1][W]|clamped[2][W]|clamped[3][W]|clamped[4][W]|clamped[5][W];
  end
  if(advance[5])begin
   base[5]<=gross_minus_fee[W-1:0];sticky[5]<=sticky[4]|gross_minus_fee[W];
   liq[5]<=liq[4];
  end
  if(advance[6])begin base[6]<=plus_liq[W-1:0];sticky[6]<=sticky[5]|plus_liq[W];end
  if(advance[7])begin base[7]<=base[6];sticky[7]<=sticky[6];end
  if(advance[8])begin
   base[8]<=base[7];inventory_s8<=inv_clamped[W-1:0];sticky[8]<=sticky[7]|inv_clamped[W];
  end
  if(advance[9])begin base[9]<=minus_inv[W-1:0];sticky[9]<=sticky[8]|minus_inv[W];end
  if(advance[10])begin base[10]<=minus_age[W-1:0];sticky[10]<=sticky[9]|minus_age[W];end
  if(advance[11])begin base[11]<=minus_lat[W-1:0];sticky[11]<=sticky[10]|minus_lat[W];end
  for(integer i=5;i<=9;i=i+1)if(advance[i])age[i]<=age[i-1];
  for(integer i=5;i<=10;i=i+1)if(advance[i])lat[i]<=lat[i-1];
 end
endmodule
