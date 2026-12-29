//-----------------------------------------------------
// Design Name : adder_4_scalar
// Function    : 4-bit ripple-carry adder with one port
//               per bit, so that it uses many inputs of
//               a logic block without a bus group file
//-----------------------------------------------------
module adder_4_scalar(a0, a1, a2, a3, b0, b1, b2, b3, cin,
                      s0, s1, s2, s3, cout);

input a0, a1, a2, a3;
input b0, b1, b2, b3;
input cin;
output s0, s1, s2, s3;
output cout;

assign {cout, s3, s2, s1, s0} = {a3, a2, a1, a0} + {b3, b2, b1, b0} + cin;

endmodule
