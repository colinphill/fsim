// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.12.3, 7.12.4: a reduction with a with clause returns the
// type of the with expression; item.index is int, so summing the indices of
// a byte array is 0+1+...+255 = 32640, not a byte.
// (Vivado xsim 2025.2.1 truncates to byte: -128.)
module top;
  byte a[256];
  initial begin
    int s;
    s = a.sum() with (item.index);
    if (s == 32640 && a.sum() with (int'(item) + 1) == 256) $display("PASS");
    else $display("FAIL %0d", s);
  end
endmodule
