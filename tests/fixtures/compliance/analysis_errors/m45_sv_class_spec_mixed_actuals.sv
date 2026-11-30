// fsim-expect: FSIM-SV-SEM-019 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 23.3.2: class parameter actuals are all named or
// all positional.
// (Vivado xsim 2025.2.1 accepts the mix; the A.4.1.1 grammar does not.)
// The parameter value assignment rule rejects it first, as for a module
// (FSIM-SV-SEM-019; the specializer's FSIM-SV-CLASS-SPEC-005 is not reached).
class Box #(int N = 1, int M = 2);
  bit [N+M-1:0] v;
endclass
module top;
  Box #(3, .M(4)) b;
endmodule
