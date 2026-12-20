// fsim-expect: FSIM-SV-CLASS-033 lines=11-21
// fsim-expect-text: has no default specialization
// fsim-expect: FSIM-SV-CLASS-033 lines=24-36
// fsim-expect-text: parameterized class-handle type 'work::top_c1::C' has no actual-association record
// fsim-expect: FSIM-SV-CLASS-033 lines=39-49
// fsim-expect-text: has no default specialization
// SPDX-License-Identifier: Apache-2.0
// Topic file: 3 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== class_handle_module_variable_no_default ====
// IEEE 1800-2023 8.25: a parameterized class whose parameter has no default
// has no default specialization, so its unadorned name cannot type a module
// variable either: every specialization overrides the parameters without
// defaults.
module top;
  class C #(int P);
    int v = P;
  endclass
  C h;
  initial $display("FAIL");
endmodule

// ==== class_handle_no_default_specialization ====
// IEEE 1800-2023 8.25: a parameterized class whose parameter has no default
// has no default specialization, so its unadorned name cannot type a class
// property: every specialization overrides the parameters without defaults.
module top_c1;
  class C #(int P);
    int v = P;
  endclass
  class Holder;
    C h;
  endclass
  Holder x;
  initial $display("FAIL");
endmodule

// ==== class_handle_procedural_variable_no_default ====
// IEEE 1800-2023 8.25: the unadorned name of a parameterized class whose
// parameter has no default cannot type a procedural variable.
module top_c2;
  class C #(int P);
    int v = P;
  endclass
  initial begin
    C h;
    $display("FAIL");
  end
endmodule
