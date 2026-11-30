// fsim-expect: FSIM-SV-SEM-018 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 23.3.2.2: a class parameter receives at most one
// actual: N is named twice.
// (Vivado xsim 2025.2.1 accepts the repeated actual; the LRM allows one.)
// The parameter value assignment rule rejects it first, as for a module
// (FSIM-SV-SEM-018; the specializer's FSIM-SV-CLASS-SPEC-002 is not reached).
class Box #(int N = 1);
  bit [N-1:0] v;
endclass
module top;
  Box #(.N(2), .N(3)) b;
endmodule
