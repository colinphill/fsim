// fsim-expect: FSIM-SV-CLASS-SPEC-004 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.20.2: a value parameter's actual is a constant
// expression: k is a variable.
// (Vivado xsim 2025.2.1: VRFC 10-2951.)
class Box #(int N = 1);
  bit [N-1:0] v;
endclass
module top;
  int k = 2;
  Box #(k) b;
endmodule
