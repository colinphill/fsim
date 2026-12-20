// fsim-expect: FSIM-SV-SEM-482 once lines=7-17
// fsim-expect: FSIM-SV-SEM-482 once lines=20-27
// SPDX-License-Identifier: Apache-2.0
// Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== m45_sv_type_operator_hierarchical ====
// IEEE 1800-2023 6.23: u.w is a hierarchical reference (23.6), which the
// expression of a type operator shall not contain (Vivado xsim 2025.2.1
// reports VRFC 10-2161 for it).
module leaf;
  logic [5:0] w;
endmodule
module top;
  leaf u ();
  var type(u.w) v;
  initial v = '0;
endmodule

// ==== m45_sv_type_operator_queue_element ====
// IEEE 1800-2023 6.23: q[0] is an element of a dynamic object (a queue,
// 7.10), which the expression of a type operator shall not reference
// (Vivado xsim 2025.2.1 reports VRFC 10-2162 for it).
module top_c2;
  int q[$];
  var type(q[0]) e;
  initial e = 1;
endmodule
