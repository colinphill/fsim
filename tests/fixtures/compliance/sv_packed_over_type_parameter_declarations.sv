// fsim: top=sv_packed_over_type_parameter_declarations
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.4.1: packed dimensions over a type parameter `U [1:0]`
// are legal in every kind of declaration when the actual is a packed type
// (a single-bit type, an enumeration, a vector): automatic and static
// variables of a procedure, the locals of a task, the formals and result of
// a function, and the members of a packed structure. elaboration rejects an
// `int` actual in each of them with FSIM-ELAB-SVTYPEPARAM-005
// (tests/app/workspace_application_test.cpp). Expected values are from the
// LRM; not verified on a commercial simulator.
typedef enum logic [1:0] { E0, E1, E2 } pair_t;

module declarations #(type U = bit, int WANT = 2);
  typedef struct packed { U [1:0] f; U g; } s_t;
  s_t s;
  bit [4:0] ok;

  task automatic task_local(output int width);
    U [1:0] t;
    width = $bits(t);
  endtask

  function automatic U [1:0] identity(input U [1:0] a);
    return a;
  endfunction

  initial begin
    int task_width;
    automatic U [1:0] a;
    static U [1:0] b;
    task_local(task_width);
    ok[0] = $bits(a) == WANT;
    ok[1] = $bits(b) == WANT;
    ok[2] = task_width == WANT;
    ok[3] = $bits(identity('0)) == WANT;
    ok[4] = $bits(s) == WANT + WANT / 2;
  end
endmodule

module sv_packed_over_type_parameter_declarations;
  declarations single();
  declarations #(logic, 2) four_state();
  declarations #(pair_t, 4) pairs();
  declarations #(logic [2:0], 6) vectors();

  initial begin
    #1;
    if (single.ok !== '1) $fatal(1, "bit: %b", single.ok);
    if (four_state.ok !== '1) $fatal(1, "logic: %b", four_state.ok);
    if (pairs.ok !== '1) $fatal(1, "pair_t: %b", pairs.ok);
    if (vectors.ok !== '1) $fatal(1, "logic [2:0]: %b", vectors.ok);
    $display("PASS");
    $finish;
  end
endmodule
