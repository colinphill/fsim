// fsim-expect: FSIM-ELAB-SVREDUCE-006 top=top
// fsim-expect-text: container reductions require integral elements
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.12.3: the array reduction methods apply to unpacked
// arrays of integral values; a real array has none, with or without a with
// clause. (Vivado xsim 2025.2.1 aborts in xelab on this design.)
module top;
  real a[3] = '{1.5, 2.25, 3.0};
  initial $display("%f", a.sum() with (item * 2.0));
endmodule
