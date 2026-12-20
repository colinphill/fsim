// fsim-expect: FSIM-SV-SEM-418 lines=9-28
// fsim-expect: FSIM-SV-CLASS-SPEC-010 once lines=31-41
// fsim-expect: FSIM-SV-CLASS-SPEC-004 once lines=44-54
// fsim-expect: FSIM-SV-SEM-484 once lines=57-71
// SPDX-License-Identifier: Apache-2.0
// Topic file: 4 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== be_sv_undeclared_type_in_class_and_package ====
// IEEE 1800-2023 6.18 and 26.3: a type identifier names a declared type. A
// package function's return type, a compilation-unit class method's return
// type and a method local here name NOPE_T, which nothing declares.
// (Vivado xsim 2025.2.1 rejects each use.)
package P;
  function NOPE_T f();
    return 1;
  endfunction
endpackage
class C_c0;
  function NOPE_T g();
    NOPE_T v;
    return v;
  endfunction
endclass
module top_c0;
  C_c0 c;
  initial $display("%0d", P::f());
endmodule
`resetall

// ==== m45_sv_class_spec_layout_overflow ====
// fsim limit: an object of a class whose properties need more bits than
// the host can address cannot be allocated (FSIM-SV-CLASS-SPEC-010).
// (Vivado xsim 2025.2.1 accepts the declaration.)
class Big;
  logic [9223372036854775807:0] first;
  logic [9223372036854775807:0] second;
endclass
module top_c1;
  Big b;
endmodule
`resetall

// ==== m45_sv_class_spec_nonconstant_actual ====
// IEEE 1800-2023 8.25, 6.20.2: a value parameter's actual is a constant
// expression: k is a variable.
// (Vivado xsim 2025.2.1: VRFC 10-2951.)
class Box #(int N = 1);
  bit [N-1:0] v;
endclass
module top_c2;
  int k = 2;
  Box #(k) b;
endmodule
`resetall

// ==== m45_sv_solve_before_nonrandom ====
// IEEE 1800-2023 18.5.10: "Only random variables are allowed, i.e., they
// shall be rand" in a solve-before ordering: payload is not random
// (F-K-SV62; Vivado xsim 2025.2.1: VRFC 10-9234 once the class is
// randomized).
class C_c3;
  int payload;
  rand bit [1:0] choice;
  constraint order {
    payload < 4;
    solve payload before choice;
  }
endclass
module top_c3;
endmodule
`resetall
