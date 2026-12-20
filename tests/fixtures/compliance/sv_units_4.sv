// fsim: top=sv_escaped_keyword_super_this_locals top=sv_interface_member_connections top=sv_packed_over_type_parameter_declarations top=sv_sva_clock_declaration_forms top=sv_sva_sampled_class_property top=sv_type_parameter_dependent_class_actual_20261125 top=sv_type_parameter_scoped_struct_20261125 top=sv_type_parameter_scoped_struct_members_20261125
// SPDX-License-Identifier: Apache-2.0
// Topic file: 8 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_escaped_keyword_super_this_locals ====
// IEEE 1800-2023 5.6.1, 5.6.2: a keyword preceded by a backslash is an
// escaped identifier, not the keyword, so locals `\super` and `\this` leave
// the keywords `super` and `this` (8.15, 8.11) denoting the base class and
// the object: `super.get()`, `super.set()` and `this.v` still reach them,
// while `\super` and `\this` name the locals. Expected values from the LRM
// and Vivado xsim 2025.2.1.
class sv_ekst_base;
  int v = 1;
  function int get();
    return v;
  endfunction
  function void set(int value);
    v = value;
  endfunction
endclass

class sv_ekst_derived extends sv_ekst_base;
  int v = 2;
  function int f();
    automatic int \super = 40;
    automatic int \this = 7;
    return super.get() + this.v;
  endfunction
  function int g();
    automatic int \super = 40;
    automatic int \this = 7;
    super.set(5);
    return \super + \this + super.get();
  endfunction
endclass

module sv_escaped_keyword_super_this_locals;
  initial begin
    static sv_ekst_derived c = new;
    static int f = c.f();
    static int g = c.g();
    if (f == 3 && g == 52 && c.v == 2)
      $display("PASS");
    else
      $display("FAIL f=%0d g=%0d v=%0d", f, g, c.v);
  end
endmodule


// ==== sv_interface_member_connections ====
// IEEE 1800-2017 25.5: members of an interface instance as event controls,
// concurrent assertion clocks (16.5) and output port actuals (23.3.3);
// 25.9: a class method waits on and writes a member through a virtual
// interface property.
interface member_bus;
  bit clk;
  bit req;
  bit [7:0] data;
  bit [7:0] count;
endinterface

module member_counter(input bit clk, input bit req, output bit [7:0] count);
  always @(posedge clk) if (req) count <= count + 1;
endmodule

class member_driver;
  virtual member_bus vif;
  function new(virtual member_bus bus);
    vif = bus;
  endfunction
  task drive(bit [7:0] value);
    @(posedge vif.clk);
    vif.data = value;
  endtask
endclass

module sv_interface_member_connections;
  member_bus bus();
  member_counter counter(.clk(bus.clk), .req(bus.req), .count(bus.count));
  member_driver driver;
  int edges;
  int passes;
  int failures;

  always @(posedge bus.clk) edges++;
  assert property (@(posedge bus.clk) bus.req) passes++;

  initial begin
    driver = new(bus);
    bus.req = 1;
    fork
      driver.drive(8'h5a);
      repeat (6) #5 bus.clk = ~bus.clk;
    join
    #1;
    if (edges != 3) failures++;
    if (bus.count != 3) failures++;
    if (bus.data != 8'h5a) failures++;
    if (passes != 3) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_packed_over_type_parameter_declarations ====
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


// ==== sv_sva_clock_declaration_forms ====
// IEEE 1800-2023 16.8, 16.12, 16.13.1, 16.14.7, 16.16, 16.16.1, A.6.5:
// legal forms of sequence and property declarations and their clocks.
//   - an event actual substituted into `@(e)` is a parenthesized event
//     expression, `@((posedge clk))` (A.6.5);
//   - an event formal whose default is $inferred_clock takes the clock of
//     the instance's context: a leading clock or a default clocking;
//   - a let instance and a cast in an assertion expression;
//   - a sequence instance as the actual of another (`s2(s1(a))` where s2's
//     body instances s1) is no recursion;
//   - without a clock from the statement, the maximal property instance's
//     unique semantic leading clock clocks it (16.16 f), also through an
//     antecedent `(@(c) a) |=> b`;
//   - sequences declared in $unit, a package (imported and qualified, a
//     package sequence naming another of its package) and a generate block.
// clk rises at 5, 15, ..., 95; clk2 at 7, 21, 35, 49, 63, 77, 91. Every
// operand is 1, so:
//   one-tick covers: 10 attempts (5..95) match;
//   two-tick sequences: attempts 5..85 match (9);
//   p_nested(a) = a ##1 b ##1 b ##1 c: attempts 5..65 (7);
//   p_multi = (@clk a ##1 b) ##1 (@clk2 b ##1 c): the clk2 part starts at
//     the first clk2 tick after the clk part ends, so attempts 5..65 end
//     at 35, 49, 63, 63, 77, 91, 91 (7);
//   p_antecedent = (@clk a) |=> b: attempts 5..85 (9).
package sva_forms_pkg;
  sequence pk_two(x);
    x ##1 x;
  endsequence
  sequence pk_uses;
    pk_two(1'b1);
  endsequence
endpackage

sequence unit_two(x);
  x ##1 x;
endsequence

module sva_forms_default(input logic clk, output int n);
  logic a = 1;
  default clocking cb @(posedge clk); endclocking
  property p_inferred(event e = $inferred_clock);
    @(e) a;
  endproperty
  initial n = 0;
  cover property (p_inferred()) n++;
endmodule

module sv_sva_clock_declaration_forms;
  import sva_forms_pkg::pk_two;
  logic clk = 0, clk2 = 0, a = 1, b = 1, c = 1;
  int d = 3;
  always #5 clk = ~clk;
  always #7 clk2 = ~clk2;
  int n_event, n_inferred, n_let, n_cast, n_nested, n_multi, n_antecedent;
  int n_unit, n_pkg, n_pkg_qualified, n_gen, n_default;
  let incr(v) = v + 1;
  property p_event(e);
    @(e) a;
  endproperty
  property p_inferred(event e = $inferred_clock);
    @(e) a;
  endproperty
  sequence s1(x);
    x ##1 b;
  endsequence
  sequence s2(x);
    s1(x) ##1 c;
  endsequence
  property p_nested(x);
    @(posedge clk) s2(s1(x));
  endproperty
  sequence m1;
    @(posedge clk) a ##1 b;
  endsequence
  sequence m2;
    @(posedge clk2) b ##1 c;
  endsequence
  property p_multi;
    m1 ##1 m2;
  endproperty
  property p_antecedent;
    (@(posedge clk) a) |=> b;
  endproperty
  cover property (p_event(posedge clk)) n_event++;
  cover property (@(posedge clk) p_inferred()) n_inferred++;
  cover property (@(posedge clk) incr(d) == 4) n_let++;
  cover property (@(posedge clk) int'(b) == 1) n_cast++;
  cover property (p_nested(a)) n_nested++;
  cover property (p_multi) n_multi++;
  cover property (p_antecedent) n_antecedent++;
  cover property (@(posedge clk) unit_two(a)) n_unit++;
  cover property (@(posedge clk) pk_two(a)) n_pkg++;
  cover property (@(posedge clk) sva_forms_pkg::pk_uses) n_pkg_qualified++;
  generate
    if (1) begin : g
      sequence gs;
        a ##1 b;
      endsequence
      cover property (@(posedge clk) gs) n_gen++;
    end
  endgenerate
  sva_forms_default u_default(.clk(clk), .n(n_default));
  initial begin
    #100;
    if (n_event == 10 && n_inferred == 10 && n_let == 10 && n_cast == 10
        && n_nested == 7 && n_multi == 7 && n_antecedent == 9
        && n_unit == 9 && n_pkg == 9 && n_pkg_qualified == 9 && n_gen == 9
        && n_default == 10)
      $display("PASS");
    else
      $display("FAIL event %0d inferred %0d let %0d cast %0d nested %0d multi %0d antecedent %0d unit %0d pkg %0d pkgq %0d gen %0d default %0d",
        n_event, n_inferred, n_let, n_cast, n_nested, n_multi, n_antecedent,
        n_unit, n_pkg, n_pkg_qualified, n_gen, n_default);
    $finish;
  end
endmodule


// ==== sv_sva_sampled_class_property ====
// IEEE 1800-2023 16.5.1: the sampled value of an object's property is its
// value in the Preponed region of the time slot, read through the objects
// the handles hold there; at time 0 it is the default sampled value: h's
// declaration assigns it an object, and each property's is its type's
// default. clk rises at 5, 15, 25, 35 (ticks k = 1..4) and falls at
// 10, 20, 30 (m = 1..3). At time 0 h.p = 7, h.q = 3 and h.in.v = 0, and
// Outer::last is h; each tick adds 1 to p and q and 10 to h.in.v in another
// process of the same time slot, so, whatever the order of the processes:
//   at tick k:  $sampled(h.p) = $sampled(Outer::last.p) = 6 + k,
//               $sampled(h.q) = 2 + k;
//   at fall m:  $sampled(h.p) = 7 + m.
// The fall at 20 replaces h.in by an object whose v is 500, in the slot of a
// reader of $sampled(h.in.v): that reader still reads the old object's 20.
// So $sampled(h.in.v) is 0, 10, 500, 510 at the ticks and 10, 20, 510 at
// the falls. At time 0 $sampled(h.p) is 0 and $sampled(h.q) is 4'bx. A
// procedural check compares $sampled(h.p) with $sampled(m_p), which the
// writer keeps equal to h.p: it passes at each of the 4 ticks. (A
// concurrent assertion shall not reference the non-static property h.p,
// 16.6; FSIM-ELAB-SVA-003.) At time 0 a sample is the default sampled
// value: h's is the object its declaration assigns, and a property's is its
// type's default, so h.in samples as null there and is not read at time 0
// (runtime_errors/be_sv_sampled_class_property_time_zero_null). (Vivado
// xsim 2025.2.1 differs from 16.5.1 here: it reads an object's property's
// current value for $sampled, failing 17 checks, and takes h as null at
// time 0 although its declaration assigns an object.)
class Inner;
  int v;
endclass

class Outer;
  static Outer last;
  Inner in;
  int p;
  logic [3:0] q;
endclass

module sv_sva_sampled_class_property;
  Outer h = new;
  Inner fresh;
  bit clk;
  int m_p;
  int errors = 0, ticks = 0, falls = 0, downs = 0, passes = 0;
  always #5 clk = ~clk;
  initial begin
    h.in = new;
    h.p = 7;
    h.q = 4'h3;
    m_p = 7;
    Outer::last = h;
    if ($sampled(h.p) !== 0) errors++;
    if ($sampled(h.q) !== 4'bxxxx) errors++;
  end
  always @(posedge clk) begin
    h.p = h.p + 1;
    h.q = h.q + 1;
    h.in.v = h.in.v + 10;
    m_p = h.p;
  end
  always @(posedge clk) begin
    ticks++;
    if ($sampled(h.p) != 6 + ticks) errors++;
    if ($sampled(Outer::last.p) != 6 + ticks) errors++;
    if ($sampled(h.q) !== 4'(2 + ticks)) errors++;
    if ($sampled(h.in.v) != (ticks <= 2 ? 10 * (ticks - 1) : 500 + 10 * (ticks - 3)))
      errors++;
  end
  always @(negedge clk) begin
    falls++;
    if (falls == 2) begin
      fresh = new;
      fresh.v = 500;
      h.in = fresh;
    end
  end
  always @(negedge clk) begin
    downs++;
    if ($sampled(h.p) != 7 + downs) errors++;
    if ($sampled(h.in.v) != (downs <= 2 ? 10 * downs : 510)) errors++;
  end
  always @(posedge clk)
    if ($sampled(h.p) == $sampled(m_p)) passes++; else errors++;
  initial begin
    #38;
    if (errors == 0 && ticks == 4 && downs == 3 && passes == 4)
      $display("PASS");
    else
      $display("FAIL errors %0d ticks %0d downs %0d passes %0d", errors, ticks,
        downs, passes);
    $finish;
  end
endmodule


// ==== sv_type_parameter_dependent_class_actual_20261125 ====
// IEEE 1800-2023 8.25, 8.25.1, 6.20.3, 7.2.1: a class type actual written as
// the dependent name `V::t`, V a type parameter bound to a class
// specialization, is the typedef t of that specialization, in the module
// instance (`E #(V::t)` in module m) and in a class specialization
// (`E #(V::t)` in class C). W#(U)::t renames U [1:0]: E's v is 2 * $bits(U)
// bits wide, and E #(W#(logic [7:0])::t) is E #(logic [1:0][7:0]) wherever it
// is written, one specialization whose static property counts the objects
// made in module bm and class specialization cb. WS#(U)::t is a packed
// structure { U a; U b; } of each specialization: its members follow U (E's
// v is 2 * $bits(U) bits wide), and WS#(byte)::t and WS#(bit [7:0])::t are
// distinct types of the same width (signed and unsigned members), so
// E #(V::t) of each module instance ms is a specialization of its own whose
// static property counts one object. A value actual reading a module parameter
// (EN #(N + 1)) folds in its instance, whose static property counts the
// N objects that instance makes. Values checked on Vivado xsim
// 2025.2.1.
class W_c1 #(type U = int);
  typedef U [1:0] t;
endclass

class WS #(type U = int);
  typedef struct packed { U a; U b; } t;
endclass

class E #(type T = bit);
  static int made;
  T v;
  function new();
    made++;
  endfunction
  function int bits();
    return $bits(v);
  endfunction
endclass

class EN #(int N = 1);
  static int made;
  bit [N-1:0] v;
  function new();
    made++;
  endfunction
  function int bits();
    return $bits(v);
  endfunction
endclass

module sv_type_parameter_dependent_class_actual_m #(
    type V = W_c1#(logic [3:0])) (output int object_bits);
  E #(V::t) e;
  initial begin
    e = new;
    object_bits = e.bits();
  end
endmodule

module sv_type_parameter_dependent_class_actual_mv #(int N = 3) (
    output int object_bits, output int made);
  EN #(N + 1) e;
  initial begin
    repeat (N) e = new;
    object_bits = e.bits();
    #1;
    made = e.made;
  end
endmodule

class C #(type V = W_c1#(logic [3:0]));
  E #(V::t) e;
  function int f();
    e = new;
    return e.bits();
  endfunction
endclass

module sv_type_parameter_dependent_class_actual_ms #(
    type V = WS#(logic [3:0])) (output int object_bits, output int made);
  E #(V::t) e;
  initial begin
    e = new;
    object_bits = e.bits();
    #1;
    made = e.made;
  end
endmodule

module sv_type_parameter_dependent_class_actual_20261125;
  int d, b, l, n4, n9, m4, m9, sd, md, sb, mbs, su, mbu, c1, c2;
  int made_b, made_l;
  sv_type_parameter_dependent_class_actual_m dm (d);
  sv_type_parameter_dependent_class_actual_m #(W_c1#(logic [7:0])) bm (b);
  sv_type_parameter_dependent_class_actual_m #(.V(W_c1#(logic [2:0]))) lm (l);
  sv_type_parameter_dependent_class_actual_mv v4 (n4, m4);
  sv_type_parameter_dependent_class_actual_mv #(8) v9 (n9, m9);
  sv_type_parameter_dependent_class_actual_ms sm (sd, md);
  sv_type_parameter_dependent_class_actual_ms #(WS#(byte)) sbyte (sb, mbs);
  sv_type_parameter_dependent_class_actual_ms #(WS#(bit [7:0])) sbit (su,
    mbu);
  C #(W_c1#(logic [7:0])) cb;
  C #(W_c1#(logic [4:0])) cl;
  initial begin
    #2;
    cb = new;
    cl = new;
    c1 = cb.f();
    c2 = cl.f();
    made_b = E#(logic [1:0][7:0])::made;
    made_l = E#(logic [1:0][4:0])::made;
    if (d == 8 && b == 16 && l == 6 && n4 == 4 && n9 == 9 && m4 == 3
        && m9 == 8 && sd == 8
        && md == 1 && sb == 16 && mbs == 1 && su == 16 && mbu == 1
        && c1 == 16 && c2 == 10 && made_b == 2 && made_l == 1)
      $display("PASS");
    else
      $display("FAIL d=%0d b=%0d l=%0d n4=%0d n9=%0d m4=%0d m9=%0d sd=%0d md=%0d sb=%0d mbs=%0d su=%0d mbu=%0d c1=%0d c2=%0d made_b=%0d made_l=%0d",
        d, b, l, n4, n9, m4, m9, sd, md, sb, mbs, su, mbu, c1, c2, made_b,
        made_l);
  end
endmodule


// ==== sv_type_parameter_scoped_struct_20261125 ====
// IEEE 1800-2023 8.25.1, 6.20.3, 7.2.1: `V::ps_t` with V a type parameter
// bound to a class specialization P#(W, T) names the packed structure
// { T a; word_t b; } of that specialization: its members are sized by the
// specialization's T and W, not by P's defaults. P#(4, col_t) (V's default)
// is 3 + 4 = 7 bits, P#(5, logic [2:0]) 3 + 5 = 8, P#(6) 1 + 6 = 7.
// Values checked on Vivado xsim 2025.2.1.
typedef enum logic [2:0] {R, G, B} col_t;

class P_c2 #(int W = 4, type T = logic);
  typedef logic [W-1:0] word_t;
  typedef struct packed { T a; word_t b; } ps_t;
  typedef struct packed { T a; logic [W-1:0] b; } qs_t;
endclass

module sv_type_parameter_scoped_struct_m #(type V = P_c2#(4, col_t)) (
    output int ps_bits, output int qs_bits);
  V::ps_t s;
  V::qs_t q;
  assign ps_bits = $bits(s);
  assign qs_bits = $bits(q);
endmodule

module sv_type_parameter_scoped_struct_20261125;
  int dp, dq, ep, eq, fp, fq;
  sv_type_parameter_scoped_struct_m d (dp, dq);
  sv_type_parameter_scoped_struct_m #(P_c2#(5, logic [2:0])) e (ep, eq);
  sv_type_parameter_scoped_struct_m #(P_c2#(6)) f (fp, fq);
  initial begin
    #1;
    if (dp == 7 && dq == 7 && ep == 8 && eq == 8 && fp == 7 && fq == 7)
      $display("PASS");
    else
      $display("FAIL d=%0d/%0d e=%0d/%0d f=%0d/%0d", dp, dq, ep, eq, fp,
        fq);
  end
endmodule


// ==== sv_type_parameter_scoped_struct_members_20261125 ====
// IEEE 1800-2023 8.25.1, 7.2, 7.3.1, 10.9.2, 11.4.14, 6.24.1: the members of
// a structure or union selected through a class scope (`V::out_t`, V a type
// parameter bound to P#(W, T)) are typed in that specialization of P
// wherever they are read: nested member selects, also through a typedef of
// a structure, member writes, named, positional and default assignment
// patterns, streaming, casts, a packed union, an unpacked structure, and a
// structure parameter's members, also selected hierarchically. Instance x
// binds P#(4, logic [1:0]), instance y P#(6, logic [2:0]).
// Values checked on Vivado xsim 2025.2.1.
class P_c3 #(int W = 4, type T = logic);
  typedef logic [W-1:0] word_t;
  typedef struct packed { T a; word_t b; } in_t;
  typedef struct packed { in_t i; logic [W:0] c; } out_t;
  typedef union packed { word_t w; logic [W-1:0] v; } u_t;
  typedef struct { T a; word_t b; logic [W:0] c; } d_t;
  typedef struct { T a = '1; word_t b = W; } di_t;
  typedef in_t al_t;
  typedef struct packed { al_t j; logic [1:0] k; } wrap_t;
endclass

module sv_type_parameter_scoped_struct_members_m
    #(type V = P_c3#(4, logic [1:0]), bit WIDE = 0) ();
  typedef V::out_t ot_t;
  localparam V::out_t LP = '{i: '{a: 1, b: 2}, c: 3};
  V::out_t o;
  V::u_t u;
  V::d_t d;
  V::di_t di;
  V::in_t s;
  V::wrap_t w;
  logic [31:0] v;
  int errors;

  task automatic check(input int id, input logic [31:0] got,
      input logic [31:0] narrow, input logic [31:0] wide);
    if (got !== (WIDE ? wide : narrow)) begin
      errors++;
      $display("FAIL %m case %0d: %h, expected %h", id, got,
        WIDE ? wide : narrow);
    end
  endtask

  initial begin
    #0;
    // $bits of selected members (7.2.1).
    check(1, $bits(o), 11, 16);
    check(2, $bits(u), 4, 6);
    check(3, $bits(o.i), 6, 9);
    check(4, $bits(o.i.b), 4, 6);
    check(5, $bits(o.c), 5, 7);
    check(6, $bits(o.i.a), 2, 3);
    check(7, $bits(d.a), 2, 3);
    check(8, $bits(d.b), 4, 6);
    check(9, $bits(d.c), 5, 7);
    check(10, $bits(w), 8, 11);
    check(11, $bits(w.j), 6, 9);
    check(12, $bits(w.j.b), 4, 6);
    // Member writes and reads.
    o = '0;
    o.i.b = '1;
    check(13, o, 'h1e0, 'h1f80);
    o.c = 5'h3;
    o.i.a = '1;
    check(14, o, 'h7e3, 'hff83);
    o = '1;
    o.i.b = '0;
    check(15, o.i, 'h30, 'h1c0);
    check(16, o.i.a, 3, 7);
    check(17, o.i.b, 0, 0);
    check(18, o.c, 'h1f, 'h7f);
    // Assignment patterns (10.9.2).
    o = '{i: '{a: 1, b: 2}, c: 3};
    check(19, o, 'h243, 'h2103);
    o = '{'{3, 1}, 2};
    check(20, o, 'h622, 'h6082);
    s = '{default: 1};
    check(21, s, 'h11, 'h41);
    // Streaming (11.4.14) and casts (6.24.1).
    o = '{i: '{a: 1, b: 2}, c: 3};
    v = {>>{o}};
    check(22, v, 'h48600000, 'h21030000);
    {>>{o}} = 20'hABCDE;
    check(23, o, 'h55e, 'habcd);
    check(24, o.i.b, 'ha, 'h17);
    v = 32'h12345;
    o = ot_t'(v);
    check(25, o, 'h345, 'h2345);
    check(26, o.i, 'h1a, 'h46);
    check(27, o.c, 'h5, 'h45);
    o = '{i: '{a: 1, b: 2}, c: 3};
    v = ot_t'(o);
    check(28, v, 'h243, 'h2103);
    // An unpacked structure and its member defaults (7.2.2).
    d = '{a: 1, b: 2, c: 3};
    check(29, d.a, 1, 1);
    check(30, d.b, 2, 2);
    check(31, d.c, 3, 3);
    d.b = '1;
    d.a = '1;
    check(32, d.a, 3, 7);
    check(33, d.b, 'hf, 'h3f);
    check(34, d.c, 3, 3);
    check(35, di.a, 3, 7);
    check(36, di.b, 4, 6);
    // A member whose type is a typedef of a structure.
    w = '1;
    w.j.a = '0;
    check(37, w, 'h3f, 'hff);
    check(38, w.j, 'hf, 'h3f);
    check(39, w.j.b, 'hf, 'h3f);
    // A packed union (7.3.1).
    u = '0;
    u.v = '1;
    check(40, u, 'hf, 'h3f);
    check(41, u.w, 'hf, 'h3f);
    // A structure parameter's members.
    check(42, LP, 'h243, 'h2103);
    check(43, LP.i, 'h12, 'h42);
    check(44, LP.i.b, 2, 2);
    check(45, LP.c, 3, 3);
  end
endmodule

module sv_type_parameter_scoped_struct_members_20261125;
  sv_type_parameter_scoped_struct_members_m x ();
  sv_type_parameter_scoped_struct_members_m
      #(.V(P_c3#(6, logic [2:0])), .WIDE(1)) y ();
  initial begin
    #1;
    if (x.errors == 0 && y.errors == 0 && x.LP.i.b == 2 && y.LP.i.b == 2
        && y.LP.c == 3)
      $display("PASS");
    else
      $display("FAIL x=%0d y=%0d hier=%h/%h/%h", x.errors, y.errors,
        x.LP.i.b, y.LP.i.b, y.LP.c);
  end
endmodule
