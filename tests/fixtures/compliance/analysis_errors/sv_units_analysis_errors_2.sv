// fsim-expect: FSIM-SV-SEM-481 once lines=8-22
// fsim-expect: FSIM-SV-SEM-018 once lines=25-36
// fsim-expect: FSIM-SV-SEM-411 once lines=39-47
// SPDX-License-Identifier: Apache-2.0
// Topic file: 3 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== m45_sv_class_property_type_reference_without_var ====
// IEEE 1800-2023 6.23: a type reference declaring a variable "shall be
// preceded by the var keyword"; a class property is a variable (8.3).
// Vivado xsim 2025.2.1 accepts it; fsim follows the normative rule (owner
// Q-m45-23, Q-m45-24).
class C;
  int x;
  type(x) p;
endclass
module top_c0;
  initial begin
    static C c = new;
    c.p = 1;
  end
endmodule
`resetall

// ==== m45_sv_class_spec_duplicate_parameter ====
// IEEE 1800-2023 8.25, 23.3.2.2: a class parameter receives at most one
// actual: N is named twice.
// (Vivado xsim 2025.2.1 accepts the repeated actual; the LRM allows one.)
// The parameter value assignment rule rejects it first, as for a module
// (FSIM-SV-SEM-018; the specializer's FSIM-SV-CLASS-SPEC-002 is not reached).
class Box #(int N = 1);
  bit [N-1:0] v;
endclass
module top_c1;
  Box #(.N(2), .N(3)) b;
endmodule
`resetall

// ==== undeclared_name_in_a_sampling_event ====
// A covergroup's sampling event names something declared (IEEE 1800-2023 19.3,
// 23.9); it makes no implicit net (6.10).
module undeclared_name_in_a_sampling_event;
  int v;
  covergroup g @(undeclared_sample);
    coverpoint v;
  endgroup
  g c = new;
endmodule
