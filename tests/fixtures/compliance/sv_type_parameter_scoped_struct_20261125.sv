// fsim: top=sv_type_parameter_scoped_struct_20261125
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 6.20.3, 7.2.1: `V::ps_t` with V a type parameter
// bound to a class specialization P#(W, T) names the packed structure
// { T a; word_t b; } of that specialization: its members are sized by the
// specialization's T and W, not by P's defaults. P#(4, col_t) (V's default)
// is 3 + 4 = 7 bits, P#(5, logic [2:0]) 3 + 5 = 8, P#(6) 1 + 6 = 7.
// Values checked on Vivado xsim 2025.2.1.
typedef enum logic [2:0] {R, G, B} col_t;

class P #(int W = 4, type T = logic);
  typedef logic [W-1:0] word_t;
  typedef struct packed { T a; word_t b; } ps_t;
  typedef struct packed { T a; logic [W-1:0] b; } qs_t;
endclass

module sv_type_parameter_scoped_struct_m #(type V = P#(4, col_t)) (
    output int ps_bits, output int qs_bits);
  V::ps_t s;
  V::qs_t q;
  assign ps_bits = $bits(s);
  assign qs_bits = $bits(q);
endmodule

module sv_type_parameter_scoped_struct_20261125;
  int dp, dq, ep, eq, fp, fq;
  sv_type_parameter_scoped_struct_m d (dp, dq);
  sv_type_parameter_scoped_struct_m #(P#(5, logic [2:0])) e (ep, eq);
  sv_type_parameter_scoped_struct_m #(P#(6)) f (fp, fq);
  initial begin
    #1;
    if (dp == 7 && dq == 7 && ep == 8 && eq == 8 && fp == 7 && fq == 7)
      $display("PASS");
    else
      $display("FAIL d=%0d/%0d e=%0d/%0d f=%0d/%0d", dp, dq, ep, eq, fp,
        fq);
  end
endmodule
