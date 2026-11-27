// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25: a localparam of a parameterized class reads the
// specialization's parameters, so a width it gives inside a method, a
// method result and a static method is the specialization's: C#(3) sees
// W = 6, C#(5) sees W = 10, C#(7) sees 14 and the default C sees 8; the
// base C #(M + 1) of D #(4) sees 10.
module top;
  class C #(int N = 4);
    localparam int W = N * 2;
    function int bits();
      logic [W-1:0] v;
      v = '1;
      return $bits(v);
    endfunction
    function logic [W-1:0] ones();
      return '1;
    endfunction
    static function int width();
      return W;
    endfunction
  endclass

  class D #(int M = 2) extends C #(M + 1);
  endclass

  int failures;

  initial begin
    static C #(3) a = new;
    static C #(5) b = new;
    static C c = new;
    static D #(4) d = new;
    if (a.bits() != 6 || b.bits() != 10 || c.bits() != 8) failures++;
    if ($bits(a.ones()) != 6 || a.ones() != 6'h3f) failures++;
    if ($bits(b.ones()) != 10 || b.ones() != 10'h3ff) failures++;
    if (C#(7)::width() != 14 || C#(3)::width() != 6) failures++;
    if (d.bits() != 10 || $bits(d.ones()) != 10) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
