// fsim-expect: FSIM-SV-SEM-424 only lines=23-31
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=34-42
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// fsim-expect: FSIM-SV-SEM-424 only lines=45-53
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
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
// fsim-expect: FSIM-SV-SEM-424 only lines=111-120
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// SPDX-License-Identifier: Apache-2.0
// Topic file: 9 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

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
