`timescale 1ns/1ps
module score_pipeline_tb;
 localparam W=16;
 logic clock=0,reset_n=0,input_valid=0,output_ready=0;
 logic input_ready,output_valid,saturated;
 logic signed [W-1:0] gross,fees,quantity,position,age,latency,wg,wf,wq,wp,wa,wl,score,out_gross,out_fees,out_quantity;
 logic [7:0] instrument,buy,sell,out_instrument,out_buy,out_sell;
 logic [63:0] cycles,accepted,emitted,stalls,saturations;
 always #5 clock=~clock;
 saturating_score_pipeline #(.WIDTH(W),.ID_WIDTH(8)) dut(.clock,.reset_n,.input_valid,.input_ready,.gross_profit(gross),.fees,.quantity,.position,.quote_age(age),.execution_latency(latency),.gross_weight(wg),.fee_weight(wf),.liquidity_weight(wq),.inventory_weight(wp),.age_weight(wa),.latency_weight(wl),.instrument_id(instrument),.buy_venue_id(buy),.sell_venue_id(sell),.output_valid,.output_ready,.score,.output_gross_profit(out_gross),.output_fees(out_fees),.output_quantity(out_quantity),.output_instrument_id(out_instrument),.output_buy_venue_id(out_buy),.output_sell_venue_id(out_sell),.saturated,.cycle_count(cycles),.accepted_count(accepted),.emitted_count(emitted),.stall_cycle_count(stalls),.saturation_count(saturations));
 integer expected[0:4095]; bit flags[0:4095]; integer tags[0:4095];
 integer sent=0,received=0,expected_sat=0,seed=173;
 integer value,exposure; bit clipped;
 function automatic integer clamp(input integer x);
   if(x>32767) return 32767;
   if(x< -32768) return -32768;
   return x;
 endfunction
 task automatic step(input integer x,output integer y,inout bit flag);
   y=clamp(x); if(y!=x) flag=1;
 endtask
 task automatic oracle;
   integer a,b,e,abspos; bit flag;
   flag=0;
   step(int'(gross)*int'(wg),a,flag);
   step(int'(fees)*int'(wf),b,flag);step(a-b,a,flag);
   step(int'(quantity)*int'(wq),b,flag);step(a+b,a,flag);
   abspos=int'(position);if(abspos<0)abspos=-abspos;if(abspos>32767)abspos=32767;
   step(abspos*int'(quantity),e,flag);step(e*int'(wp),b,flag);step(a-b,a,flag);
   step(int'(age)*int'(wa),b,flag);step(a-b,a,flag);
   step(int'(latency)*int'(wl),b,flag);step(a-b,a,flag);
   expected[sent]=a;flags[sent]=flag;tags[sent]=int'(instrument);
   expected_sat+=int'(flag);sent++;
 endtask
 always @(posedge clock) if(reset_n) begin
   if(output_valid&&output_ready) begin
     if(received>=sent||score!==16'(expected[received])||saturated!==flags[received]||out_instrument!==8'(tags[received])||out_buy!==8'(tags[received]+1)||out_sell!==8'(tags[received]+2))
       $fatal(1,"mismatch index=%0d score=%0d expected=%0d",received,score,expected[received]);
     received++;
   end
   if(input_valid&&input_ready) oracle();
 end
 task automatic drive(input integer n);
   gross=$random(seed);fees=$random(seed);quantity=$random(seed);position=$random(seed);age=$random(seed);latency=$random(seed);
   wg=$random(seed)%8;wf=$random(seed)%8;wq=$random(seed)%8;wp=$random(seed)%8;wa=$random(seed)%8;wl=$random(seed)%8;
   if(n%3==0) begin gross=10;fees=2;quantity=5;position=-4;age=3;latency=2;wg=2;wf=3;wq=1;wp=2;wa=1;wl=1;end
   instrument=n;buy=n+1;sell=n+2;
 endtask
 integer n; bit transferred;
 initial begin
   repeat(3) @(negedge clock);reset_n=1;
   for(n=0;n<2048;n++) begin
     drive(n);input_valid=1;transferred=0;
     while(!transferred) begin
       output_ready=($unsigned($random(seed))%4)!=0;
       @(posedge clock);transferred=input_ready;
       @(negedge clock);
     end
   end
   input_valid=0;output_ready=1;
   while(received<sent) @(negedge clock);
   if(sent!=2048||accepted!=sent||emitted!=received||saturations!=expected_sat||stalls==0)$fatal(1,"counter mismatch");
   $display("PASS randomized vectors=%0d saturations=%0d stalls=%0d",received,saturations,stalls);
   $finish;
 end
 initial begin #1000000;$fatal(1,"timeout");end
endmodule
