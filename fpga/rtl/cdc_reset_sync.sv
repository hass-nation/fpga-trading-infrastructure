`timescale 1ns/1ps
// Common asynchronous assertion, local synchronous release. A stopped
// clock remains in reset until it has observed two rising edges.
module cdc_reset_sync(input logic clock, async_reset_n, output logic reset_n);
 (* ASYNC_REG = "TRUE" *) logic [1:0] release_pipe;
 always_ff @(posedge clock or negedge async_reset_n)
  if(!async_reset_n) release_pipe <= 2'b00;
  else release_pipe <= {release_pipe[0],1'b1};
 assign reset_n=release_pipe[1];
endmodule
