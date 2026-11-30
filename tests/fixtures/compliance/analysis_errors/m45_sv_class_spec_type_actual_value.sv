// fsim-expect: FSIM-SV-CLASS-SPEC-003 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.20.3: the actual of a type parameter is a data
// type: 4 is a value.
// (Vivado xsim 2025.2.1: VRFC 10-3094.)
class Box #(type T = int);
  T v;
endclass
module top;
  Box #(4) b;
endmodule
