// fsim: top=sv_dependent_type_actual_20261125
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 6.20.3, 23.10: in a module with a type parameter
// V bound to a class, `V::t` is a dependent name: it names the typedef t of
// the class specialization V is bound to in each instance of the module.
// As the actual of a module type parameter (holder #(V::t)) and of a class
// type parameter (E #(V::t)::x_t) it is that type: logic [3:0] [1:0] (8 bits)
// for the default W#(logic [3:0]), 16 bits for W#(logic [7:0]) and 6 bits
// for W#(logic [2:0]).
// The local declaration (`direct`) and the class actual (`through_class`)
// were checked on Vivado xsim 2025.2.1; xsim 2025.2.1 sizes
// holder #(V::t) by V's default (8 bits) in every instance, which 6.20.3
// does not allow, so the module-actual values are from the LRM.
class W #(type U = int);
  typedef U [1:0] t;
endclass

class E #(type T = bit);
  typedef T x_t;
endclass

module sv_dependent_type_actual_holder #(type T = bit) (output int bits);
  T h;
  assign bits = $bits(h);
endmodule

module sv_dependent_type_actual_m #(type V = W#(logic [3:0])) (
    output int direct_bits, output int holder_bits, output int class_bits);
  V::t direct;
  E #(V::t)::x_t through_class;
  sv_dependent_type_actual_holder #(V::t) hv (holder_bits);
  assign direct_bits = $bits(direct);
  assign class_bits = $bits(through_class);
endmodule

module sv_dependent_type_actual_20261125;
  int dd, dh, dc, bd, bh, bc, ld, lh, lc;
  sv_dependent_type_actual_m d (dd, dh, dc);
  sv_dependent_type_actual_m #(W#(logic [7:0])) b (bd, bh, bc);
  sv_dependent_type_actual_m #(.V(W#(logic [2:0]))) l (ld, lh, lc);
  initial begin
    #1;
    if (dd == 8 && dh == 8 && dc == 8 && bd == 16 && bh == 16 && bc == 16
        && ld == 6 && lh == 6 && lc == 6)
      $display("PASS");
    else
      $display("FAIL d=%0d/%0d/%0d b=%0d/%0d/%0d l=%0d/%0d/%0d", dd, dh,
        dc, bd, bh, bc, ld, lh, lc);
  end
endmodule
