`timescale 1ns/1ps
// One packet per market frame, little-endian lanes, 4 full words and a
// six-byte final word. Even malformed packets produce exactly one frame
// at their explicit last boundary, so the descriptor stream stays aligned.
module wide_market_frame_decoder(
 input logic clock,reset_n,
 input logic word_valid,output logic word_ready,
 input logic [63:0] word_data,input logic [7:0] word_keep,
 input logic word_last,word_batch_last,
 output logic frame_valid,input logic frame_ready,
 output logic [303:0] frame_data,output logic frame_malformed,frame_batch_last
);
 logic [2:0] beat; // Saturates at 5 while discarding an oversized packet.
 logic bad;
 logic [303:0] assembled;
 logic beat_bad;
 logic [303:0] next_data;
 assign word_ready=!frame_valid||frame_ready;
 always_comb begin
  next_data=assembled;
  case(beat)
   0:next_data[63:0]=word_data;
   1:next_data[127:64]=word_data;
   2:next_data[191:128]=word_data;
   3:next_data[255:192]=word_data;
   4:next_data[303:256]=word_data[47:0];
   default:next_data=assembled;
  endcase
  beat_bad=(word_batch_last&&!word_last)||
   (word_last?(beat!=4||word_keep!=8'h3f):(beat>=4||word_keep!=8'hff));
 end
 always_ff @(posedge clock or negedge reset_n)begin
  if(!reset_n)begin
   beat<=0;bad<=0;assembled<=0;frame_valid<=0;frame_data<=0;frame_malformed<=0;frame_batch_last<=0;
  end else begin
   if(frame_valid&&frame_ready)frame_valid<=0;
   if(word_valid&&word_ready)begin
    if(word_last)begin
     frame_data<=next_data;
     frame_malformed<=bad||beat_bad||next_data[63:0]==0||next_data[287:256]==0||
      next_data[295:288]<1||next_data[295:288]>5||next_data[303:296]>1;
     frame_batch_last<=word_batch_last;frame_valid<=1;
     beat<=0;bad<=0;assembled<=0;
    end else begin
     assembled<=next_data;bad<=bad||beat_bad;
     if(beat<5)beat<=beat+1;
    end
   end
  end
 end
endmodule
