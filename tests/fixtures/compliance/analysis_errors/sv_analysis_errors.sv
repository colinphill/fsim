// fsim-expect: FSIM-SV-SEM-486 lines=7-24
// fsim-expect: FSIM-SV-SEM-481 once lines=27-35
// SPDX-License-Identifier: Apache-2.0
// Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== be_r5_sv_untyped_pattern_equality ====
// IEEE 1800-2023 10.9: an assignment pattern without a type "shall be used
// only in assignment-like contexts", which give it its type; an operand of
// an equality operator is not one. Each comparison below writes an untyped
// pattern as an operand (owner ruling 12-04, gate BE); the typed form
// `int_queue_t'{1, 2}` is the legal spelling. Vivado xsim 2025.2.1 runs all
// three, recorded as X-BE-R5-APEQ.
module top;
  typedef int int_queue_t[$];
  typedef int fixed_t[3];
  int q[$] = '{1, 2};
  fixed_t f = '{1, 2, 3};
  bit ok;
  initial begin
    ok = q == '{1, 2};
    ok = '{1, 2, 3} != f;
    ok = q == int_queue_t'{1, 2};
  end
endmodule

// ==== m45_sv_type_reference_without_var ====
// IEEE 1800-2023 6.23: "when it is used in a variable declaration, it shall
// be preceded by the var keyword": `type(x) y;` declares a variable through
// a type reference without `var`. Vivado xsim 2025.2.1 accepts it; fsim
// follows the normative rule (owner Q-m45-23).
module top_c1;
  int x;
  type(x) y;
  initial y = x;
endmodule
