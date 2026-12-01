// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9.1: '{default: v} sets every element of an unpacked
// array; a large automatic array keeps a design of ordinary size (one fill
// loop, the value evaluated per element as before), and keyed members
// interleave with the defaulted runs.
module top;
  int n;
  function int g(); n++; return n; endfunction
  task automatic f();
    int a[1 << 20] = '{default: 7};
    int b[40] = '{3: 50, default: g()};
    if (a[0] == 7 && a[(1 << 20) - 1] == 7 && b[0] == 1 && b[2] == 3
        && b[3] == 50 && b[4] == 4 && b[39] == 39 && n == 39)
      $display("PASS");
    else $display("FAIL %0d %0d %0d %0d n=%0d", a[0], b[2], b[3], b[4], n);
  endtask
  initial f();
endmodule
