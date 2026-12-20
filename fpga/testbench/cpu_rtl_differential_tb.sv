`timescale 1ns/1ps
module cpu_rtl_differential_tb;
 localparam N=512;logic clock=0,reset_n=0,input_valid=0,input_ready,output_valid,output_ready=0,saturated;
 logic signed[63:0]gross,fees,quantity,position,age,latency,wg,wf,wq,wp,wa,wl,score,out_gross,out_fees,out_quantity;
 logic[15:0]instrument,buy,sell,out_instrument,out_buy,out_sell;logic[63:0]cycles,accepted,emitted,stalls,saturations;
 logic signed[63:0]vg[0:N-1],vf[0:N-1],vq[0:N-1],vp[0:N-1],va[0:N-1],vl[0:N-1],vwg[0:N-1],vwf[0:N-1],vwq[0:N-1],vwp[0:N-1],vwa[0:N-1],vwl[0:N-1],expected[0:N-1];
 logic expected_sat[0:N-1];logic[15:0]vi[0:N-1],vb[0:N-1],vs[0:N-1];integer received=0,sent=0,fd,n,rc;logic transferred;logic[63:0]vector_id;logic[31:0]lfsr=32'h1badf00d;
 always #5 clock=~clock;
`ifdef PIPELINED_SCORE
 pipelined_saturating_score #(.WIDTH(64),.ID_WIDTH(16))dut(.clock,.reset_n,.input_valid,.input_ready,.gross_profit(gross),.fees,.quantity,.position,.quote_age(age),.execution_latency(latency),.gross_weight(wg),.fee_weight(wf),.liquidity_weight(wq),.inventory_weight(wp),.age_weight(wa),.latency_weight(wl),.instrument_id(instrument),.buy_venue_id(buy),.sell_venue_id(sell),.output_valid,.output_ready,.score,.output_gross_profit(out_gross),.output_fees(out_fees),.output_quantity(out_quantity),.output_instrument_id(out_instrument),.output_buy_venue_id(out_buy),.output_sell_venue_id(out_sell),.saturated,.cycle_count(cycles),.accepted_count(accepted),.emitted_count(emitted),.stall_cycle_count(stalls),.saturation_count(saturations));
`else
 saturating_score_pipeline #(.WIDTH(64),.ID_WIDTH(16))dut(.clock,.reset_n,.input_valid,.input_ready,.gross_profit(gross),.fees,.quantity,.position,.quote_age(age),.execution_latency(latency),.gross_weight(wg),.fee_weight(wf),.liquidity_weight(wq),.inventory_weight(wp),.age_weight(wa),.latency_weight(wl),.instrument_id(instrument),.buy_venue_id(buy),.sell_venue_id(sell),.output_valid,.output_ready,.score,.output_gross_profit(out_gross),.output_fees(out_fees),.output_quantity(out_quantity),.output_instrument_id(out_instrument),.output_buy_venue_id(out_buy),.output_sell_venue_id(out_sell),.saturated,.cycle_count(cycles),.accepted_count(accepted),.emitted_count(emitted),.stall_cycle_count(stalls),.saturation_count(saturations));
`endif
 always @(negedge clock)if(reset_n)begin lfsr<={lfsr[30:0],lfsr[31]^lfsr[21]^lfsr[1]^lfsr[0]};output_ready<=lfsr[2:0]!=0;end
 always @(posedge clock)if(reset_n&&output_valid&&output_ready)begin
  if(received>=sent||score!==expected[received]||saturated!==expected_sat[received]||out_gross!==vg[received]||out_fees!==vf[received]||out_quantity!==vq[received]||out_instrument!==vi[received]||out_buy!==vb[received]||out_sell!==vs[received])$fatal(1,"CPU/RTL mismatch vector=%0d score=%0d expected=%0d",received,score,expected[received]);received=received+1;
 end
 initial begin
  fd=$fopen("score_vectors.txt","r");if(!fd)$fatal(1,"cannot open score_vectors.txt");
  for(n=0;n<N;n=n+1)begin rc=$fscanf(fd,"%h %h %h %h %h %h %h %h %h %h %h %h %h %h %d %h %h %h\n",vector_id,vg[n],vf[n],vq[n],vp[n],va[n],vl[n],vwg[n],vwf[n],vwq[n],vwp[n],vwa[n],vwl[n],expected[n],expected_sat[n],vi[n],vb[n],vs[n]);if(rc!=18)$fatal(1,"bad vector line %0d fields=%0d",n,rc);end $fclose(fd);
  repeat(3)@(negedge clock);reset_n=1;
  @(negedge clock);gross=123;fees=1;quantity=1;position=0;age=0;latency=0;wg=1;wf=0;wq=0;wp=0;wa=0;wl=0;instrument=16'hdead;buy=1;sell=2;input_valid=1;
  @(posedge clock);#1;if(!input_ready)$fatal(1,"poison not accepted");@(negedge clock);reset_n=0;input_valid=0;#1;if(output_valid)$fatal(1,"reset did not flush pipeline");@(negedge clock);reset_n=1;
  for(n=0;n<N;n=n+1)begin @(negedge clock);gross=vg[n];fees=vf[n];quantity=vq[n];position=vp[n];age=va[n];latency=vl[n];wg=vwg[n];wf=vwf[n];wq=vwq[n];wp=vwp[n];wa=vwa[n];wl=vwl[n];instrument=vi[n];buy=vb[n];sell=vs[n];input_valid=1;transferred=0;while(!transferred)begin @(posedge clock);transferred=input_ready;end sent=sent+1;@(negedge clock);input_valid=0;end
  while(received<N)@(negedge clock);output_ready=1;@(posedge clock);#1;
  if(accepted!==N||emitted!==N||stalls==0)$fatal(1,"counter mismatch accepted=%0d emitted=%0d stalls=%0d",accepted,emitted,stalls);
  $display("PASS CPU/RTL vectors=%0d stalls=%0d saturations=%0d",received,stalls,saturations);$finish;
 end
 initial begin #2000000;$fatal(1,"timeout");end
endmodule
