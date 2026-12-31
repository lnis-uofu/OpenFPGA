//-------------------------------------------------------
// 8-bit square: both operands of the multiplier are the same input
//-------------------------------------------------------
module square_8(
  input [7:0] a,
  output [15:0] y);

  assign y = a * a;

endmodule
