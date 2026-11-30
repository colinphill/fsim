// fsim-expect: FSIM-SV-CLASS-SPEC-010 once
// SPDX-License-Identifier: Apache-2.0
// fsim limit: an object of a class whose properties need more bits than
// the host can address cannot be allocated (FSIM-SV-CLASS-SPEC-010).
// (Vivado xsim 2025.2.1 accepts the declaration.)
class Big;
  logic [9223372036854775807:0] first;
  logic [9223372036854775807:0] second;
endclass
module top;
  Big b;
endmodule
