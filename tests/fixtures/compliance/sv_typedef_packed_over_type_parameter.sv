// fsim: top=sv_typedef_packed_over_type_parameter std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.4.1: packed arrays are made of only the single bit data
// types (bit, logic, reg), enumerated types, and other packed arrays and
// structures. A typedef that declares packed dimensions over a type
// parameter (in a class, selected as V::arr_t, or in a module) is legal for
// such actuals; elaboration rejects `shortint` or `int` actuals with
// FSIM-ELAB-SVTYPEPARAM-005 (tests/app/workspace_application_test.cpp).
// Expected values are from the LRM; not yet verified on a commercial
// simulator.
typedef enum logic [1:0] { E0, E1, E2 } pair_t;

class packed_owner #(type U = bit);
  typedef U [2:0] arr_t;
endclass

module class_user #(type V = packed_owner#(bit));
  V::arr_t a;
endmodule

module typedef_user #(type U = bit);
  typedef U [1:0] t;
  t x;
endmodule

module sv_typedef_packed_over_type_parameter;
  class_user defaulted();
  class_user #(packed_owner#(logic)) four_state();
  typedef_user #(logic) bits();
  typedef_user #(pair_t) pairs();

  initial begin
    #1;
    if ($bits(defaulted.a) != 3)
      $fatal(1, "packed_owner#(bit)::arr_t: %0d", $bits(defaulted.a));
    if ($bits(four_state.a) != 3)
      $fatal(1, "packed_owner#(logic)::arr_t: %0d", $bits(four_state.a));
    four_state.a = 3'bx01;
    #1;
    if (four_state.a[0] !== 1'b1 || four_state.a[2] !== 1'bx)
      $fatal(1, "packed_owner#(logic)::arr_t is four-state: %b",
        four_state.a);
    if ($bits(bits.x) != 2)
      $fatal(1, "typedef logic [1:0]: %0d", $bits(bits.x));
    if ($bits(pairs.x) != 4)
      $fatal(1, "typedef pair_t [1:0]: %0d", $bits(pairs.x));
    $display("PASS");
    $finish;
  end
endmodule
