// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.18, 6.23: `typedef type(e) t;` declares t as the type of
// the expression e: int, logic [7:0], and the 16-bit type of y + 16'h0
// (11.6.1). Values verified on Vivado xsim 2025.2.1.
module top;
  int x;
  logic [7:0] y;
  typedef type(x) tx;
  typedef type(y) ty;
  typedef type(y + 16'h0) tw;
  tx a;
  ty b;
  tw c;
  int failures;
  initial begin
    a = -5;
    b = 8'hA5;
    c = 16'hBEEF;
    if (a != -5 || b != 8'hA5 || c != 16'hBEEF) failures++;
    if ($bits(tx) != 32 || $bits(ty) != 8 || $bits(tw) != 16) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
