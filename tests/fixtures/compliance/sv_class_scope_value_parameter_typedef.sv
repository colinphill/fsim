// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 6.18: `T::word_t` through a module type parameter
// T bound to a specialization of the value-parameterized class C #(W) names
// that specialization's typedef `logic [W-1:0]`: 12 bits for C #(12), 8 for
// the default C #(8) and 3 for C #(3), for a module signal and for a
// variable of a procedural block, and for a class property through a local
// type parameter.
class C #(int W = 4);
  typedef logic [W-1:0] word_t;
endclass

class P #(type T = C #(4));
  localparam type w_t = T::word_t;
  w_t x;
endclass

module m #(type T = C #(8), int WANT = 8);
  T::word_t y;
  bit ok;
  initial begin
    T::word_t z;
    z = '1;
    ok = $bits(y) == WANT && $bits(z) == WANT
      && z == {WANT{1'b1}};
  end
endmodule

module top;
  m #(C #(12), 12) u();
  m w();
  m #(.T(C #(3)), .WANT(3)) v();
  P #(C #(16)) p = new;
  initial begin
    #1;
    if (u.ok && w.ok && v.ok && $bits(p.x) == 16) $display("PASS");
    else $display("FAIL %b%b%b %0d", u.ok, w.ok, v.ok, $bits(p.x));
  end
endmodule
