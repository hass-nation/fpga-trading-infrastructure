module binary_message_decoder (
  input logic clock, input logic reset_n,
  input logic byte_valid, output logic byte_ready, input logic [7:0] byte_data,
  output logic message_valid, input logic message_ready,
  output logic [63:0] output_sequence, output logic [63:0] order_id,
  output logic signed [63:0] price, output logic signed [63:0] quantity,
  output logic [31:0] instrument, output logic [7:0] message_type,
  output logic side, output logic malformed,
  output logic [63:0] accepted_byte_count, output logic [63:0] emitted_message_count,
  output logic [63:0] malformed_message_count
);
  logic [7:0] bytes [0:37];
  logic [5:0] index;
  integer i;
  assign byte_ready = ~message_valid | message_ready;
  always_ff @(posedge clock or negedge reset_n) begin
    if (!reset_n) begin
      index<=0; message_valid<=0; accepted_byte_count<=0;
      emitted_message_count<=0; malformed_message_count<=0;
    end else begin
      if (message_valid && message_ready) begin message_valid<=0; emitted_message_count<=emitted_message_count+1; end
      if (byte_valid && byte_ready) begin
        accepted_byte_count<=accepted_byte_count+1;
        bytes[index]<=byte_data;
        if (index==37) begin
          index<=0; message_valid<=1;
          output_sequence<=0; order_id<=0; price<=0; quantity<=0; instrument<=0;
          for(i=0;i<8;i=i+1) begin
            output_sequence[i*8 +: 8] <= bytes[i]; order_id[i*8 +: 8] <= bytes[8+i];
            price[i*8 +: 8] <= bytes[16+i]; quantity[i*8 +: 8] <= bytes[24+i];
          end
          instrument[7:0]<=bytes[32]; instrument[15:8]<=bytes[33];
          instrument[23:16]<=bytes[34]; instrument[31:24]<=bytes[35];
          message_type<=bytes[36]; side<=byte_data[0];
          malformed <= ({bytes[7],bytes[6],bytes[5],bytes[4],bytes[3],bytes[2],bytes[1],bytes[0]}==0) ||
                       ({bytes[35],bytes[34],bytes[33],bytes[32]}==0) ||
                       (bytes[36]<1) || (bytes[36]>5) || (byte_data>1);
          if (({bytes[7],bytes[6],bytes[5],bytes[4],bytes[3],bytes[2],bytes[1],bytes[0]}==0) ||
              ({bytes[35],bytes[34],bytes[33],bytes[32]}==0) ||
              (bytes[36]<1) || (bytes[36]>5) || (byte_data>1)) malformed_message_count<=malformed_message_count+1;
        end else index<=index+1;
      end
    end
  end
endmodule
