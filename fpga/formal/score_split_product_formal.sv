// Check actual partial-product RTL against a full-width behavioral multiply
// under arbitrary independent stage enables, including hold and overlap.
module score_split_product_formal #(parameter integer W=4)(
 input logic clock,partial_enable,cross_enable,combine_enable,
 input logic signed [W-1:0] a,b
);
 wire signed [2*W-1:0] product;
 score_split_product #(.W(W)) dut(.*);
 logic signed [2*W-1:0] ref_partial,ref_cross,ref_product;
 always @(posedge clock)begin
  if(partial_enable)ref_partial<=a*b;
  if(cross_enable)ref_cross<=ref_partial;
  if(combine_enable)ref_product<=ref_cross;
 end
 always @* assert(product==ref_product);
endmodule
