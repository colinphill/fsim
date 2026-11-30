// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.18, 6.23, 8.25: in a parameterized class, `typedef
// type(x) t;` and a property `var type(x) q;` take the type of x in each
// specialization: byte in C#(byte), int in the default C. Values verified on
// Vivado xsim 2025.2.1.
class C #(type T = int);
  T x;
  typedef type(x) t;
  t p;
  var type(x) q;
endclass
module top;
  int failures;
  initial begin
    static C #(byte) c = new;
    static C d = new;
    c.p = -1;
    c.q = 8'sh7f;
    d.p = 70000;
    d.q = -70000;
    if (c.p != -1 || $bits(c.p) != 8 || c.q != 127 || $bits(c.q) != 8) failures++;
    if (d.p != 70000 || $bits(d.p) != 32 || d.q != -70000 || $bits(d.q) != 32) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
