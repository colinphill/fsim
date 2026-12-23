// fsim-expect: FSIM-ELAB-SVREDUCE-006 top=top
// fsim-expect-text: container reductions require integral elements
// fsim-expect: FSIM-ELAB-SVIFACE-015 top=top_c1
// fsim-expect-text: reads a component through a virtual interface, which its implicit sensitivity list would hold
// fsim-expect: FSIM-ELAB-SVCAST-003 top=top_c2
// fsim-expect-text: a SystemVerilog casting size must be a positive, supported integral width
// fsim-expect: FSIM-ELAB-SVENUM-001 top=top_c4
// fsim-expect-text: enum literal 'A' does not fit the base type of 'e_t'
// fsim-expect: FSIM-ELAB-068 top=top_c6
// fsim-expect-text: compatible direction
// fsim-expect: FSIM-ELAB-SVREPL-001 top=top_c8
// fsim-expect-text: a replication concatenation requires a nonnegative constant count
// fsim-expect: FSIM-ELAB-DEFPARAM-007 top=m
// fsim-expect-text: defparam 'm.n.p' resolved to 'm.n' before the hierarchy was elaborated but resolves to 'm.n.m.n' in the elaborated hierarchy
// fsim-expect: FSIM-ELAB-DEFPARAM-006 top=top_c9
// fsim-expect-text: defparam 'u3.P' in 'top_c9.g' changes a parameter outside that generate block or instance array element
// fsim-expect: FSIM-ELAB-DEFPARAM-006 top=top_c10
// fsim-expect-text: defparam 'lp[1].c.Q' in 'top_c10.lp[0].z' changes a parameter outside that generate block or instance array element
// fsim-expect: FSIM-ELAB-HIR-001 top=top_c11
// fsim-expect-text: an assignment pattern has 2 items for 3 array elements (IEEE 1800-2023 10.9.1)
// fsim-expect: FSIM-ELAB-PARAM-005 top=top_c12
// fsim-expect-text: an assignment pattern has 2 items for 128 array elements (IEEE 1800-2023 10.9.1)
// fsim-expect: FSIM-ELAB-SVUNION-001 top=sv_imported_tagged_union_delayed_write
// fsim-expect-text: selected union writes require a time-free scalar
// fsim-expect: FSIM-ELAB-SVSTREAM-003 top=top_c13
// fsim-expect-text: are not a whole number of its 4-bit elements
// fsim-expect: FSIM-ELAB-ROOT-001 top=top_c14
// fsim-expect-text: cannot be referenced hierarchically (IEEE 1800-2023 6.21, 9.3.5)
// fsim-expect: FSIM-ELAB-PARAM-005 top=top_c15
// fsim-expect-text: the first index of a part-select shall address a more significant bit than the second (IEEE 1800-2023 11.5.1)
// fsim-expect: FSIM-ELAB-HIR-001 top=top_c16
// fsim-expect-text: unsupported static class property expression
// fsim-expect: FSIM-ELAB-HIR-001 top=top_c17
// fsim-expect-text: unsupported static class property expression
// fsim-expect: FSIM-ELAB-HIR-001 top=top_c18
// fsim-expect-text: unsupported static class property expression
// SPDX-License-Identifier: Apache-2.0
// Topic file: 18 elaboration error designs, each its own case (run_elaboration_error.cmake).

// ==== be1_sv_real_array_reduction ====
// IEEE 1800-2023 7.12.3: the array reduction methods apply to unpacked
// arrays of integral values; a real array has none, with or without a with
// clause. (Vivado xsim 2025.2.1 aborts in xelab on this design.)
module top;
  real a[3] = '{1.5, 2.25, 3.0};
  initial $display("%f", a.sum() with (item * 2.0));
endmodule

// ==== be_r5_sv_virtual_interface_always_comb_read ====
// IEEE 1800-2023 9.2.2.2.1: always_comb and always_latch are sensitive to
// what they and the functions they call read; 25.9: a component of the
// interface instance a virtual interface designates cannot be used in a
// sensitivity list. The always_comb reads one directly, the always_latch
// through a function (owner ruling 12-04, gate BE). Vivado xsim 2025.2.1
// runs both, recorded as X-BE-R5-VIALWAYS.
interface bus_if;
  logic [3:0] d;
endinterface
module top_c1;
  bus_if b0();
  virtual bus_if vif = b0;
  logic en = 1;
  logic [3:0] x, y;
  function automatic logic [3:0] rd();
    return vif.d;
  endfunction
  always_comb x = vif.d;
  always_latch if (en) y = rd();
endmodule

// ==== child_cast_size ====
// IEEE 1800-2023 6.24.1, 23.10: a size cast's constant must be positive;
// the instance overrides P with 0, so `P'(a)` in the child is illegal there.
module child #(parameter int P = 4);
  logic [7:0] a, r;
  initial r = P'(a);
endmodule
module top_c2;
  child #(.P(0)) u();
endmodule

// ==== child_enum_literal_overflow ====
// IEEE 1800-2023 6.19, 23.10: an instance's parameter values give its
// declarations their meaning; with W = 2 the base type of e_t is
// logic [1:0], and the literal value 5 does not fit it. The rule holds in
// an instance below the root as at the root.
module child_c3 #(parameter int W = 8);
  typedef enum logic [W-1:0] { A = 5, B } e_t;
  e_t e;
  initial $display("%0d", e);
endmodule
module top_c4;
  child_c3 #(.W(2)) u();
endmodule

// ==== child_part_select_direction ====
// IEEE 1800-2023 11.5.1: a constant part-select's range follows the
// direction of the vector's declared range; `a[0:3]` of a descending
// `logic [7:0]` is illegal, in an instance below the root as at the root.
module child_c5 #(parameter int L = 0, parameter int R = 3);
  logic [7:0] a;
  logic [3:0] r;
  initial r = a[L:R];
endmodule
module top_c6;
  child_c5 u();
endmodule

// ==== child_replication_count ====
// IEEE 1800-2023 11.4.12, 23.10: a replication count is a nonnegative
// constant; the instance overrides N with -1, so the replication in the
// child is illegal there.
module child_c7 #(parameter int N = 1);
  logic [3:0] a;
  logic [7:0] r;
  initial r = {N{a}};
endmodule
module top_c8;
  child_c7 #(.N(-1)) u();
endmodule

// ==== defparam_early_resolution ====
// IEEE 1800-2023 23.10.4.2 (the example of the clause): the defparam is
// resolved before the conditional generate, to m1's own p, which makes the
// condition true; in the elaborated hierarchy `m.n.p` names the parameter
// of m2 in generate block m instead, which is an error.
module m;
  m1 n();
endmodule

module m1;
  parameter p = 2;
  defparam m.n.p = 1;
  generate
    if (p == 1) begin : m
      m2 n();
    end
  endgenerate
endmodule

module m2;
  parameter p = 3;
endmodule

// ==== defparam_generate_outside ====
// IEEE 1800-2023 23.10.1: a defparam in or under a generate block instance
// shall not change a parameter outside that hierarchy. The first name u3
// resolves upward (23.8) to the module's instance top.u3, outside g.
module sub #(parameter int P = 1) ();
endmodule

module top_c9;
  sub u3();
  generate if (1) begin : g
    sub u2();
    defparam u3.P = 9;
  end endgenerate
endmodule

// ==== defparam_loop_other_iteration ====
// IEEE 1800-2023 23.10.1: each instantiation of a generate block is a
// separate hierarchy scope, so a defparam in one iteration of a loop
// generate may not target a parameter of another iteration.
module leaf #(parameter int Q = 1) ();
endmodule

module top_c10;
  genvar i;
  for (i = 0; i < 2; i++) begin : lp
    leaf c();
    if (i == 0) begin : z
      defparam lp[1].c.Q = 7;
    end
  end
endmodule

// ==== sv_array_pattern_item_count ====
// IEEE 1800-2023 10.9.1: a positional assignment pattern has one item for each
// element of the array.
module top_c11;
  parameter int A [3] = '{1, 2};
  initial $display("%p", A);
endmodule

// ==== sv_constant_pattern_item_count ====
// IEEE 1800-2023 10.9.1, 11.10: a vector is an array of single bits for an
// assignment pattern, so a positional pattern gives one item per bit. Two
// 64-bit items are no concatenation.
module top_c12;
  parameter logic [127:0] P = '{64'd1, 64'd2};
  initial $display("%h", P);
endmodule

// ==== sv_imported_tagged_union_delayed_write ====
// A delayed write to a member of an element of an imported array of tagged unions is refused as one of the module's
// own union is (IEEE 1800-2017 7.3.2, 26.3).
package sv_imported_tagged_union_objects;
    typedef union tagged packed { logic [7:0] A; logic [7:0] B; } tagged_t;
    tagged_t shared [0:1];
endpackage

module sv_imported_tagged_union_delayed_write;
    import sv_imported_tagged_union_objects::*;
    logic [7:0] value = 8'h11;
    initial shared[1].A <= #1 value;
endmodule

// ==== sv_stream_unpack_partial_element ====
// IEEE 1800-2023 11.4.14.4, 6.24.3: a variable-size target of a streaming
// unpack is resized as in a cast to take the bits the fixed-size targets
// leave; 6 bits are not a whole number of 4-bit elements, a size difference
// found at elaboration because every width is constant.
module top_c13;
  bit [3:0] n[$];

  initial begin
    {>>{n}} = 6'b101011;
    $display("n has %0d elements", n.size());
  end
endmodule

// ==== unnamed_scope_hierarchical_reference ====
// IEEE 1800-2023 9.3.5: an item declared in an unnamed block that declares
// items, or in a named block within one, cannot be referenced
// hierarchically; `step` is under the unnamed begin of the procedure.
module top_c14;
  initial begin
    int i;
    begin : step
      logic y;
      y = 1'b1;
    end
  end
  initial #1 $display("y=%b", top_c14.step.y);
endmodule

// ==== constant part-select in reversed order ====
// IEEE 1800-2023 11.5.1: the first index of a part-select addresses a more
// significant bit than the second.
module top_c15;
  parameter logic [7:0] D = 8'b10010110;
  parameter logic [3:0] X = D[0:3];
  initial $display("%b", X);
endmodule

// ==== class constants without an end ====
// IEEE 1800-2023 8.25: specializations that select each other without end
// give their constants no value.
class endless_c16 #(int N = 1);
  localparam int X = endless_c16#(N + 1)::X;
endclass
module top_c16;
  initial $display("%0d", endless_c16#(1)::X);
endmodule
class endless_a_c17 #(int N = 1);
  localparam int X = endless_b_c17#(N)::X + 1;
endclass
class endless_b_c17 #(int N = 1);
  localparam int X = endless_a_c17#(N)::X + 1;
endclass
module top_c17;
  initial $display("%0d", endless_a_c17#(1)::X);
endmodule
class endless_c18 #(int N = 1);
  localparam int X = endless_c18#(N + 1)::X + endless_c18#(N + 2)::X;
endclass
module top_c18;
  initial $display("%0d", endless_c18#(1)::X);
endmodule
