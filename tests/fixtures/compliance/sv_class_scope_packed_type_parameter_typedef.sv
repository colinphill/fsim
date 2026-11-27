// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 7.4.1: `V::arr_t` through a module type parameter
// V bound to a specialization of E #(type U) names E's typedef `U [2:0]`
// with U as the actual binds it: three logic [3:0] elements in u (12
// bits), three logic [4:0] in v (15 bits) and three bits in w, the default
// E #(bit) (3 bits).
class E #(type U = bit);
  typedef U [2:0] arr_t;
endclass

module m #(type V = E #(bit), int WANT = 3);
  V::arr_t a;
  bit ok;
  initial ok = $bits(a) == WANT;
endmodule

module top;
  m #(E #(logic [3:0]), 12) u();
  m #(.V(E #(logic [4:0])), .WANT(15)) v();
  m w();
  initial begin
    #1;
    if (u.ok && v.ok && w.ok) $display("PASS");
    else $display("FAIL %b%b%b", u.ok, v.ok, w.ok);
  end
endmodule
