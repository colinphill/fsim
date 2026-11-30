// fsim-expect: FSIM-SV-CLASS-SPEC-006 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.20.3: a type parameter without a default needs
// an actual where the class is specialized: Box names T's default.
// (Vivado xsim 2025.2.1: VRFC 10-3617.)
class Box #(type T);
  T v;
endclass
module top;
  Box b;
endmodule
