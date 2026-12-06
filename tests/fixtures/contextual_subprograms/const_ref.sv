// SPDX-License-Identifier: Apache-2.0
//
// A `const ref` formal denotes its actual variable for the whole call (IEEE
// 1800-2023 13.5.2): ones() reads a and b through it (with
// FSIM_SHARED_SUBPROGRAMS=1 one contextual program serves both, REPLAN R3),
// and f() sees the write it makes to c by name through its formal.
// Output verified on Vivado xsim 2025.2.1.
package ctx_q;
  function automatic int ones(const ref logic [7:0] s);
    int count = 0;
    for (int i = 0; i < 8; i++)
      if (s[i]) count++;
    return count;
  endfunction
endpackage
module top;
  import ctx_q::*;
  logic [7:0] a = 8'b1011_0000;
  logic [7:0] b = 8'b1111_1110;
  logic [7:0] c = 8'h5a;
  function automatic logic [7:0] f(const ref logic [7:0] s);
    c = 8'h00;
    return s;
  endfunction
  initial begin
    #1 $display("ctx a=%0d", ones(a));
    $display("ctx b=%0d", ones(b));
    a = 8'hff;
    $display("ctx a2=%0d", ones(a));
    $display("ctx f=%h", f(c));
  end
  initial begin
    #2 $display("ctx b2=%0d", ones(b));
  end
endmodule
