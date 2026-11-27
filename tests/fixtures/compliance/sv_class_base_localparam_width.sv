// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.13, 8.15, 8.25: a derived class names a parameter or
// local parameter of its base class, a public element it inherits, as a
// constant: in a width inside a method and as a value. The base C #(M + 1)
// of D #(4) has N = 5 and W = 10; the base C #(3) of E has W = 6; the
// unparameterized base B gives W0 = 6 and W1 = 7.
module top;
  class C #(int N = 4);
    localparam int W = N * 2;
  endclass

  class D #(int M = 2) extends C #(M + 1);
    function int width();
      logic [W-1:0] v;
      v = '1;
      return $bits(v);
    endfunction
    function int value();
      return W + N;
    endfunction
  endclass

  class E extends C #(3);
    function int width();
      logic [W-1:0] v;
      return $bits(v);
    endfunction
  endclass

  class B;
    localparam int W0 = 6;
    localparam int W1 = W0 + 1;
  endclass

  class F extends B;
    function int width();
      logic [W1-1:0] v;
      v = '1;
      return $bits(v) + 100 * (v == 7'h7f) + 1000 * W0;
    endfunction
  endclass

  int failures;

  initial begin
    static D #(4) d = new;
    static D dd = new;
    static E e = new;
    static F f = new;
    if (d.width() != 10 || d.value() != 15) failures++;
    if (dd.width() != 6 || dd.value() != 9) failures++;
    if (e.width() != 6) failures++;
    if (f.width() != 6107) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
