// fsim-expect: FSIM-ELAB-SVA-003 top=top
// fsim-expect-text: non-static class property 'p'
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 16.6: the argument of a sampled value function in a
// concurrent assertion is an assertion expression, so it shall not
// reference the non-static class property h.p either.
// (Vivado xsim 2025.2.1 rejects it: VRFC 10-8421.)
class C;
  bit p;
endclass
module top;
  bit clk;
  C h = new;
  always #5 clk = !clk;
  a1: assert property (@(posedge clk) !$rose(h.p));
endmodule
