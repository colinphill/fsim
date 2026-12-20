// fsim-expect: FSIM-SV-SEM-486 lines=25-42
// fsim-expect: FSIM-SV-SEM-481 once lines=45-53
// fsim-expect: FSIM-SV-SEM-424 only lines=56-64
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=67-75
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=78-86
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=89-97
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=100-108
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=111-119
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=122-130
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=133-141
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=144-153
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// SPDX-License-Identifier: Apache-2.0
// Topic file: 11 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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

// ==== sv_packed_dimensions_class_property_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// int, an integer type of predefined width, takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-3184 cannot have packed dimensions of type).
module t;
  class D; int [1:0] m; endclass
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_event_declaration_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// an event takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-4982 syntax error near).
module t_c1;
  event [1:0] e;
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_function_event_argument_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// an event takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-4982 syntax error near).
module t_c2;
  function void g(event [1:0] a); endfunction
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_function_int_argument_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// int, an integer type of predefined width, takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-3184 cannot have packed dimensions of type).
module t_c3;
  function void f(int [1:0] a); endfunction
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_struct_int_member_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// int, an integer type of predefined width, takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-3184 cannot have packed dimensions of type).
module t_c4;
  struct packed { int [1:0] m; } s;
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_struct_real_member_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// real takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-3184 cannot have packed dimensions of type).
module t_c5;
  struct packed { real [1:0] m; } s;
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_typedef_event_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// an event takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-4982 syntax error near).
module t_c6;
  typedef event [1:0] t2;
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_typedef_int_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// int, an integer type of predefined width, takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-3184 cannot have packed dimensions of type).
module t_c7;
  typedef int [1:0] t2;
  initial $display("PASS");
endmodule

// ==== sv_packed_dimensions_typedef_type_reference_20261128 ====
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// a type reference takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-4982 syntax error near).
module t_c8;
  int x;
  typedef type(x) [1:0] t3;
  initial $display("PASS");
endmodule
