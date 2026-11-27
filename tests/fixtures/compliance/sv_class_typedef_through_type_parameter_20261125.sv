// fsim: top=sv_class_typedef_through_type_parameter_20261125
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 6.18: in class Q #(type X), `typedef X::word_t
// xw_t` names the typedef word_t of the class specialization X is bound to;
// Q#(P#(10))::xw_t is P#(10)::word_t (10 bits) and Q#()::xw_t is
// P#(8)::word_t (8 bits, X's default). A typedef of that typedef
// (`typedef X::dword_t xdw_t`, dword_t = word_t [1:0]) follows it: 6 bits
// for Q#(P#(3)), 16 for Q#().
// Values checked on Vivado xsim 2025.2.1.
class P #(int W = 4);
  typedef logic [W-1:0] word_t;
  typedef word_t [1:0] dword_t;
endclass

class Q #(type X = P#(8));
  typedef X::word_t xw_t;
  typedef X::dword_t xdw_t;
endclass

module sv_class_typedef_through_type_parameter_20261125;
  Q#(P#(10))::xw_t v;
  Q#(P#(3))::xdw_t w;
  Q#()::xw_t d;
  Q#()::xdw_t dd;
  initial begin
    if ($bits(v) == 10 && $bits(w) == 6 && $bits(d) == 8 && $bits(dd) == 16)
      $display("PASS");
    else
      $display("FAIL v=%0d w=%0d d=%0d dd=%0d", $bits(v), $bits(w), $bits(d),
        $bits(dd));
  end
endmodule
