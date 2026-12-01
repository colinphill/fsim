// fsim-expect: FSIM-ELAB-SVA-003 top=top
// fsim-expect-text: non-static class property 'p'
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 16.6: "Expressions shall not reference non-static class
// properties or methods" in concurrent assertions; h.p is one even though
// the handle h is a static variable. The action block may read it.
// (Vivado xsim 2025.2.1 rejects it: VRFC 10-8421.)
class C;
  int p;
endclass
module top;
  bit clk;
  C h = new;
  always #5 clk = !clk;
  a1: assert property (@(posedge clk) h.p == 0)
    else $display("p=%0d", h.p);
endmodule
