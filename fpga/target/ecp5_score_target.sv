module ecp5_score_target #(
  parameter integer WIDTH = 32
) (
  input  logic clock,
  input  logic reset_n,
  output logic output_valid,
  output logic signed [WIDTH-1:0] score,
  output logic saturated
);
  logic [63:0] stimulus;
  logic [127:0] expanded_stimulus;
  logic input_ready;
  logic [63:0] cycle_count, accepted_count, emitted_count, stall_cycle_count, saturation_count;
  logic signed [WIDTH-1:0] output_gross_profit, output_fees, output_quantity;
  logic [7:0] output_instrument_id, output_buy_venue_id, output_sell_venue_id;
  assign expanded_stimulus = {stimulus, stimulus};

  always_ff @(posedge clock or negedge reset_n) begin
    if (!reset_n)
      stimulus <= 64'h1;
    else if (input_ready)
      stimulus <= {stimulus[62:0], stimulus[63] ^ stimulus[62] ^ stimulus[60] ^ stimulus[59]};
  end

  // This deterministic self-stimulus wrapper makes the complete scorer placeable with
  // only clock/reset and observation pins. It is an implementation harness, not a board interface.
  saturating_score_pipeline #(.WIDTH(WIDTH), .ID_WIDTH(8)) scorer (
    .clock, .reset_n, .input_valid(1'b1), .input_ready,
    .gross_profit($signed(expanded_stimulus[WIDTH-1:0])),
    .fees($signed(expanded_stimulus[WIDTH+7:8])),
    .quantity($signed(expanded_stimulus[WIDTH+15:16])),
    .position($signed(expanded_stimulus[WIDTH+23:24])),
    .quote_age($signed(expanded_stimulus[WIDTH+31:32])),
    .execution_latency($signed(expanded_stimulus[WIDTH+39:40])),
    .gross_weight($signed(expanded_stimulus[WIDTH+47:48])),
    .fee_weight($signed(expanded_stimulus[WIDTH+55:56])),
    .liquidity_weight($signed(expanded_stimulus[WIDTH+63:64])),
    .inventory_weight($signed(expanded_stimulus[WIDTH+71:72])),
    .age_weight($signed(expanded_stimulus[WIDTH+79:80])),
    .latency_weight($signed(expanded_stimulus[WIDTH+87:88])),
    .instrument_id(stimulus[7:0]), .buy_venue_id(stimulus[15:8]), .sell_venue_id(stimulus[23:16]),
    .output_valid, .output_ready(1'b1), .score,
    .output_gross_profit, .output_fees, .output_quantity,
    .output_instrument_id, .output_buy_venue_id, .output_sell_venue_id,
    .saturated, .cycle_count, .accepted_count, .emitted_count,
    .stall_cycle_count, .saturation_count
  );
endmodule
