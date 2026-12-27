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
