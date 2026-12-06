// SPDX-License-Identifier: Apache-2.0
//
// A package task reading a `const ref` formal (IEEE 1800-2023 13.5.2) on
// several variables: with FSIM_SHARED_SUBPROGRAMS=1 one contextual program
// serves the calls on a and b (REPLAN R3), including a call from a second
// process. Output verified on Vivado xsim 2025.2.1.
package ctx_t;
  task automatic count(const ref logic [7:0] s, output int n);
    n = 0;
    for (int i = 0; i < 8; i++)
      if (s[i]) n++;
  endtask
endpackage
module top;
  import ctx_t::*;
  logic [7:0] a = 8'b1011_0000;
  logic [7:0] b = 8'b1111_1110;
  int n;
  initial begin
    #1 count(a, n); $display("ctx a=%0d", n);
    count(b, n); $display("ctx b=%0d", n);
    a = 8'hff;
    count(a, n); $display("ctx a2=%0d", n);
  end
  initial begin
    int m;
    #2 count(b, m); $display("ctx b2=%0d", m);
  end
endmodule
