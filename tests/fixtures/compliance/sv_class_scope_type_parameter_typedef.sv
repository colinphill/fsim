// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1: `X::T` through a module type parameter X bound to a
// specialization of a parameterized class names that specialization's
// typedef, so T is the class's type parameter as the actual binds it: byte
// in u1, shortint in u2, and the default bit in u3, for a module signal and
// for a variable of a procedural block.
class C #(type U = bit);
  typedef U T;
endclass

module m #(type X = C, int WANT = 1);
  X::T y;
  bit ok;
  initial begin
    X::T z;
    ok = $bits(y) == WANT && $bits(z) == WANT;
  end
endmodule

module top;
  m #(C #(byte), 8) u1();
  m #(C #(shortint), 16) u2();
  m u3();
  initial begin
    #1;
    if (u1.ok && u2.ok && u3.ok) $display("PASS");
    else $display("FAIL %b%b%b", u1.ok, u2.ok, u3.ok);
  end
endmodule
