// fsim-expect: FSIM-SV-SEM-483 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.11: "The this keyword shall only be used within
// non-static class methods, constraints, inlined constraint methods, or
// covergroups embedded within classes"; a property declaration is none of
// these, the operand of type(this) included (owner Q-m45-26, strict 8.11).
// (Vivado xsim 2025.2.1 stops with SIGSEGV on it.)
class Single;
  static var type(this) m_inst;
endclass
module top;
endmodule
