// fsim-expect: FSIM-SV-SEM-483 once lines=8-18
// fsim-expect: FSIM-SV-SEM-482 once lines=21-33
// fsim-expect: FSIM-SV-SEM-483 once lines=36-46
// SPDX-License-Identifier: Apache-2.0
// Topic file: 3 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== m45_sv_this_static_method ====
// IEEE 1800-2023 8.11, 8.10: `this` is not available in a static method
// (F-K-SV61; Vivado xsim 2025.2.1: VRFC 10-865).
class C_c0;
  int k;
  static function int f();
    return this.k;
  endfunction
endclass
module top_c0;
endmodule
`resetall

// ==== m45_sv_type_operator_class_property ====
// IEEE 1800-2023 6.23: the expression of a type operator "shall not contain
// any hierarchical references or references to elements of dynamic
// objects": h.nib is a property of a class object reached through a handle
// (Vivado xsim 2025.2.1 reports VRFC 10-2162 for it).
class C_c1;
  bit [3:0] nib;
endclass
module top_c1;
  C_c1 h = new;
  var type(h.nib) n;
  initial n = 4'hf;
endmodule
`resetall

// ==== m45_sv_type_this_static_property ====
// IEEE 1800-2023 8.11: "The this keyword shall only be used within
// non-static class methods, constraints, inlined constraint methods, or
// covergroups embedded within classes"; a property declaration is none of
// these, the operand of type(this) included (owner Q-m45-26, strict 8.11).
// (Vivado xsim 2025.2.1 stops with SIGSEGV on it.)
class Single;
  static var type(this) m_inst;
endclass
module top_c2;
endmodule
`resetall
