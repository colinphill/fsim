// SPDX-License-Identifier: Apache-2.0
//
// Tasks without timing controls called from several processes.
package util;
  task automatic sum_to(input int n, output int s);
    s = 0;
    for (int i = 1; i <= n; i++) s += i * i;
  endtask
  task automatic swap(inout int a, inout int b);
    int t = a; a = b; b = t;
  endtask
endpackage

module top;
  import util::*;
  int r1, r2, r3;
  task automatic scale(input int x, output int y);
    y = x * 7 + 1;
  endtask
  task automatic count_bits(input logic [15:0] v, ref int n);
    n = 0;
    foreach (v[i]) n += v[i];
  endtask
  initial begin
    automatic int a, b, c;
    sum_to(10, a); scale(a, b); swap(a, b);
    count_bits(16'hF0F3, c);
    r1 = a * 3 + b + c;
  end
  initial begin
    automatic int a, b, c;
    sum_to(4, a); scale(5, b); swap(a, b);
    count_bits(16'h0101, c);
    r2 = a * 5 + b * 2 + c;
  end
  initial begin
    automatic int a, b;
    #1 sum_to(7, a); scale(a, b);
    r3 = a + b;
    $display("ctx r1=%0d", r1);
    $display("ctx r2=%0d", r2);
    $display("ctx r3=%0d", r3);
  end
endmodule
