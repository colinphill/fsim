// fsim-expect: FSIM-SV-SEM-482 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: u.w is a hierarchical reference (23.6), which the
// expression of a type operator shall not contain (Vivado xsim 2025.2.1
// reports VRFC 10-2161 for it).
module leaf;
  logic [5:0] w;
endmodule
module top;
  leaf u ();
  var type(u.w) v;
  initial v = '0;
endmodule
