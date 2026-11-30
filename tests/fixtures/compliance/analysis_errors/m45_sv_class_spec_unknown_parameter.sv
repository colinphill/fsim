// fsim-expect: FSIM-SV-CLASS-SPEC-001 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 23.3.2.2: a named class parameter actual shall name
// a parameter of the class: Box has no parameter M.
// (Vivado xsim 2025.2.1: VRFC 10-3223.)
class Box #(int N = 1);
  bit [N-1:0] v;
endclass
module top;
  Box #(.M(2)) b;
endmodule
