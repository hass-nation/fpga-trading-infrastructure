module saturating_score_pipeline #(
  parameter integer WIDTH = 32,
  parameter integer ID_WIDTH = 16
) (
  input  logic clock,
  input  logic reset_n,
  input  logic input_valid,
  output logic input_ready,
  input  logic signed [WIDTH-1:0] gross_profit,
  input  logic signed [WIDTH-1:0] fees,
  input  logic signed [WIDTH-1:0] quantity,
  input  logic signed [WIDTH-1:0] position,
  input  logic signed [WIDTH-1:0] quote_age,
  input  logic signed [WIDTH-1:0] execution_latency,
  input  logic signed [WIDTH-1:0] gross_weight,
  input  logic signed [WIDTH-1:0] fee_weight,
  input  logic signed [WIDTH-1:0] liquidity_weight,
  input  logic signed [WIDTH-1:0] inventory_weight,
  input  logic signed [WIDTH-1:0] age_weight,
  input  logic signed [WIDTH-1:0] latency_weight,
  input  logic [ID_WIDTH-1:0] instrument_id,
  input  logic [ID_WIDTH-1:0] buy_venue_id,
  input  logic [ID_WIDTH-1:0] sell_venue_id,
  output logic output_valid,
  input  logic output_ready,
  output logic signed [WIDTH-1:0] score,
  output logic signed [WIDTH-1:0] output_gross_profit,
  output logic signed [WIDTH-1:0] output_fees,
  output logic signed [WIDTH-1:0] output_quantity,
  output logic [ID_WIDTH-1:0] output_instrument_id,
  output logic [ID_WIDTH-1:0] output_buy_venue_id,
  output logic [ID_WIDTH-1:0] output_sell_venue_id,
  output logic saturated,
  output logic [63:0] cycle_count,
  output logic [63:0] accepted_count,
  output logic [63:0] emitted_count,
  output logic [63:0] stall_cycle_count,
  output logic [63:0] saturation_count
);
  function automatic logic signed [WIDTH:0] sat_add(input logic signed [WIDTH-1:0] a,input logic signed [WIDTH-1:0] b);
    logic signed [WIDTH:0] extended;
    logic signed [WIDTH-1:0] maximum,minimum;
    begin
      maximum={1'b0,{(WIDTH-1){1'b1}}}; minimum={1'b1,{(WIDTH-1){1'b0}}}; extended={a[WIDTH-1],a}+{b[WIDTH-1],b};
      if(extended>$signed({1'b0,maximum})) sat_add={1'b1,maximum}; else if(extended<$signed({1'b1,minimum})) sat_add={1'b1,minimum}; else sat_add={1'b0,extended[WIDTH-1:0]};
    end
  endfunction
  function automatic logic signed [WIDTH:0] sat_sub(input logic signed [WIDTH-1:0] a,input logic signed [WIDTH-1:0] b);
    logic signed [WIDTH:0] extended;
    logic signed [WIDTH-1:0] maximum,minimum;
    begin
      maximum={1'b0,{(WIDTH-1){1'b1}}}; minimum={1'b1,{(WIDTH-1){1'b0}}}; extended={a[WIDTH-1],a}-{b[WIDTH-1],b};
      if(extended>$signed({1'b0,maximum})) sat_sub={1'b1,maximum}; else if(extended<$signed({1'b1,minimum})) sat_sub={1'b1,minimum}; else sat_sub={1'b0,extended[WIDTH-1:0]};
    end
  endfunction
  function automatic logic signed [WIDTH:0] sat_mul(input logic signed [WIDTH-1:0] a,input logic signed [WIDTH-1:0] b);
    logic signed [(2*WIDTH)-1:0] product,maximum_extended,minimum_extended;
    logic signed [WIDTH-1:0] maximum,minimum;
    begin
      maximum={1'b0,{(WIDTH-1){1'b1}}}; minimum={1'b1,{(WIDTH-1){1'b0}}}; product=a*b; maximum_extended={{WIDTH{1'b0}},maximum}; minimum_extended={{WIDTH{1'b1}},minimum};
      if(product>maximum_extended) sat_mul={1'b1,maximum}; else if(product<minimum_extended) sat_mul={1'b1,minimum}; else sat_mul={1'b0,product[WIDTH-1:0]};
    end
  endfunction

  logic stage_valid;
  logic signed [WIDTH-1:0] s_gross,s_fees,s_quantity,s_position,s_age,s_latency,s_wg,s_wf,s_wq,s_wp,s_wa,s_wl;
  logic [ID_WIDTH-1:0] s_instrument,s_buy,s_sell;
  logic signed [WIDTH:0] arithmetic_result;
  logic signed [WIDTH-1:0] calculated_score,absolute_position,exposure;
  logic calculated_saturated;
  logic output_slot_ready;

  always_comb begin
    calculated_score='0; calculated_saturated=1'b0;
    arithmetic_result=sat_mul(s_gross,s_wg); calculated_score=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH];
    arithmetic_result=sat_mul(s_fees,s_wf); calculated_saturated=calculated_saturated|arithmetic_result[WIDTH]; arithmetic_result=sat_sub(calculated_score,arithmetic_result[WIDTH-1:0]); calculated_score=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH];
    arithmetic_result=sat_mul(s_quantity,s_wq); calculated_saturated=calculated_saturated|arithmetic_result[WIDTH]; arithmetic_result=sat_add(calculated_score,arithmetic_result[WIDTH-1:0]); calculated_score=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH];
    absolute_position=s_position[WIDTH-1]?(s_position=={1'b1,{(WIDTH-1){1'b0}}}?{1'b0,{(WIDTH-1){1'b1}}}:-s_position):s_position;
    arithmetic_result=sat_mul(absolute_position,s_quantity); exposure=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH]; arithmetic_result=sat_mul(exposure,s_wp); calculated_saturated=calculated_saturated|arithmetic_result[WIDTH]; arithmetic_result=sat_sub(calculated_score,arithmetic_result[WIDTH-1:0]); calculated_score=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH];
    arithmetic_result=sat_mul(s_age,s_wa); calculated_saturated=calculated_saturated|arithmetic_result[WIDTH]; arithmetic_result=sat_sub(calculated_score,arithmetic_result[WIDTH-1:0]); calculated_score=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH];
    arithmetic_result=sat_mul(s_latency,s_wl); calculated_saturated=calculated_saturated|arithmetic_result[WIDTH]; arithmetic_result=sat_sub(calculated_score,arithmetic_result[WIDTH-1:0]); calculated_score=arithmetic_result[WIDTH-1:0]; calculated_saturated=calculated_saturated|arithmetic_result[WIDTH];
  end

  assign output_slot_ready=~output_valid|output_ready;
  assign input_ready=~stage_valid|output_slot_ready;
  always_ff @(posedge clock or negedge reset_n) begin
    if(!reset_n) begin stage_valid<=1'b0;output_valid<=1'b0;cycle_count<=0;accepted_count<=0;emitted_count<=0;stall_cycle_count<=0;saturation_count<=0; end
    else begin
      cycle_count<=cycle_count+1;
      if(output_valid&&output_ready) emitted_count<=emitted_count+1;
      if(output_valid&&!output_ready) stall_cycle_count<=stall_cycle_count+1;
      if(output_slot_ready) begin
        output_valid<=stage_valid;
        if(stage_valid) begin score<=calculated_score;saturated<=calculated_saturated;output_gross_profit<=s_gross;output_fees<=s_fees;output_quantity<=s_quantity;output_instrument_id<=s_instrument;output_buy_venue_id<=s_buy;output_sell_venue_id<=s_sell;if(calculated_saturated)saturation_count<=saturation_count+1;end
      end
      if(input_ready) begin
        stage_valid<=input_valid;
        if(input_valid) begin s_gross<=gross_profit;s_fees<=fees;s_quantity<=quantity;s_position<=position;s_age<=quote_age;s_latency<=execution_latency;s_wg<=gross_weight;s_wf<=fee_weight;s_wq<=liquidity_weight;s_wp<=inventory_weight;s_wa<=age_weight;s_wl<=latency_weight;s_instrument<=instrument_id;s_buy<=buy_venue_id;s_sell<=sell_venue_id;accepted_count<=accepted_count+1;end
      end
    end
  end
endmodule
