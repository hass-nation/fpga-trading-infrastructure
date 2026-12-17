`timescale 1ns/1ps
module top_k_tb;
 localparam W=16;localparam K=4;logic clock=0,reset_n=0,clear=0,valid=0,ready;logic signed[W-1:0]cs,cn,cq,rs,rn,rq;logic[7:0]ci,cb,cv,ri,rb,rv;logic[2:0]count;logic[1:0]index;logic result_valid;logic[63:0]accepted,discarded;
 always #5 clock=~clock;
 top_k_selector #(.WIDTH(W),.ID_WIDTH(8),.K(K))dut(.clock,.reset_n,.clear,.candidate_valid(valid),.candidate_ready(ready),.candidate_score(cs),.candidate_net_profit(cn),.candidate_quantity(cq),.candidate_instrument(ci),.candidate_buy_venue(cb),.candidate_sell_venue(cv),.result_count(count),.result_index(index),.result_valid,.result_score(rs),.result_net_profit(rn),.result_quantity(rq),.result_instrument(ri),.result_buy_venue(rb),.result_sell_venue(rv),.accepted_count(accepted),.discarded_count(discarded));
 task send(input integer s,n,q,i,b,v);begin @(negedge clock);cs=s;cn=n;cq=q;ci=i;cb=b;cv=v;valid=1;@(negedge clock);valid=0;end endtask
 task check(input integer x,s,n,q,i,b,v);begin index=x;#1;if(!result_valid||rs!==s||rn!==n||rq!==q||ri!==i||rb!==b||rv!==v)$fatal(1,"rank %0d mismatch score=%0d",x,rs);end endtask
 initial begin repeat(3)@(negedge clock);reset_n=1;send(10,8,5,3,2,4);send(20,1,1,9,8,7);send(10,8,5,2,1,9);send(15,9,9,4,2,3);send(10,8,5,1,1,8);send(-5,99,99,1,1,1);@(posedge clock);#1;if(count!==4||accepted!==6||discarded!==2)$fatal(1,"counter mismatch");check(0,20,1,1,9,8,7);check(1,15,9,9,4,2,3);check(2,10,8,5,1,1,8);check(3,10,8,5,2,1,9);$display("PASS top-k");$finish;end
endmodule
