// fsim: top=top_c3 top=top_c6 top=be_sv_class_extends_type_parameter top=be_sv_enclosing_class_scoped_type top=be_sv_mailbox_parameterized_types top=be_sv_mailbox_put_conversions top=be_sv_sampled_class_property_procedural top=be_sv_wait_triggered_later top=top_c21 top=m45_sv_class_dependent_member_select top=top_c27 top=top_c29 top=top_c31 top=top_c32 top=top_c34 top=top_c35 top=m45_sv_function_result_member_scope top=m45_sv_function_result_member_select top=top_c43 top=m45_sv_return_assignment_pattern
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== be_r5_sv_virtual_interface_class_method_calls ====
// IEEE 1800-2023 25.9, 8.4, 8.11: tasks and functions called through a
// virtual interface handle held by a class property, in a method (`vif.t()`,
// `this.vif.t()`, `this.vif.sub.f()`) and through an object (`dv.vif.t()`,
// `dv.vif.sub.f()`), run on the instance the handle designates (b1) and on
// its nested instance. Elaboration finds the handle, the object and the
// nested instance from the call's record (gate BE R5; the `this.` and
// object forms were rejected before, FSIM-ELAB-HIR-001). (Vivado xsim
// 2025.2.1 runs the nested calls on b0.sub and returns wrong values:
// "RES 31 100 7 1032 '{4,3,6,13} ..."; recorded as X-BE-R5-VICALL.)
interface sub_if;
  int n;
  function int f(int a); return a + n; endfunction
  task t(int a); n += a; endtask
endinterface
interface bus_if_c1;
  int n;
  sub_if sub();
  function int f(int a); return a * 2 + n; endfunction
  task t(int a); n += a; endtask
endinterface
class drv_c2;
  virtual bus_if_c1 vif;
  int r[4];
  task run();
    vif.t(1);
    vif.sub.t(2);
    r[0] = vif.f(1);
    r[1] = vif.sub.f(1);
    this.vif.t(4);
    r[2] = this.vif.f(2);
    this.vif.sub.t(8);
    r[3] = this.vif.sub.f(3);
  endtask
endclass
module top_c3;
  // Typed patterns: an untyped one has no type outside an assignment-like
  // context (10.8, 10.9).
  typedef int r4_t[4];
  typedef int q2_t[2];
  bus_if_c1 b0();
  bus_if_c1 b1();
  drv_c2 dv;
  int q[2];
  initial begin
    b0.n = 100; b1.n = 10; b0.sub.n = 1000; b1.sub.n = 7;
    dv = new;
    dv.vif = b1;
    dv.run();
    dv.vif.t(16);
    q[0] = dv.vif.f(1);
    dv.vif.sub.t(32);
    q[1] = dv.vif.sub.f(1);
    if (b1.n == 31 && b0.n == 100 && b1.sub.n == 49 && b0.sub.n == 1000
        && dv.r == r4_t'{13, 10, 19, 20} && q == q2_t'{33, 50})
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %p %p", b1.n, b0.n, b1.sub.n, b0.sub.n,
               dv.r, q);
  end
endmodule


// ==== be_r5_sv_virtual_interface_clocking_event ====
// IEEE 1800-2023 14.3, 14.13 and 25.9: `@(h.cb)` waits for the clocking
// event of block cb in the interface instance the virtual interface handle
// designates when the wait begins. The handle is a variable (`vif`), an
// element of an array of handles (`vifs[1]`), a modport handle (`vmp`), a
// class property read in a method (`vif`) or through an object (`dv.vif`),
// or a variable of another instance named hierarchically (`t.vif`, 23.6).
// A member through an object's handle (`dv.vif.clk`) is waited on the same
// way. The handles designate b1, whose clock is offset from b0's, so each
// wait ends on b1's edges (gate BE R5: the block's event found by the
// name's record, never by joining or splitting the name's text).
// (Vivado xsim 2025.2.1 disagrees: it waits on the first instance's clock,
// b0's, for every form but the class method, "FAIL '{15,35,55,75,87,105,
// 125}"; with both clocks equal it agrees. Recorded as X-BE-R5-VICB.)
interface bus_if_c4(input logic clk);
  logic [3:0] d;
  clocking cb @(posedge clk);
    input d;
  endclocking
  modport mp(clocking cb);
endinterface
module holder;
  virtual bus_if_c4 vif;
endmodule
class drv_c5;
  virtual bus_if_c4 vif;
  task wait_twice();
    repeat (2) @(vif.cb);
  endtask
endclass
module top_c6;
  logic clk0 = 0;
  logic clk1 = 0;
  always #5 clk0 = ~clk0;
  initial #2 forever #5 clk1 = ~clk1;
  bus_if_c4 b0(clk0);
  bus_if_c4 b1(clk1);
  holder t();
  virtual bus_if_c4 vif;
  virtual bus_if_c4 vifs[2];
  virtual bus_if_c4.mp vmp;
  drv_c5 dv;
  time ends[$];
  initial begin
    vif = b1;
    t.vif = b1;
    vifs[0] = b0;
    vifs[1] = b1;
    vmp = b1;
    dv = new;
    dv.vif = b1;
    repeat (2) @(vif.cb);
    ends.push_back($time);
    repeat (2) @(t.vif.cb);
    ends.push_back($time);
    repeat (2) @(vifs[1].cb);
    ends.push_back($time);
    repeat (2) @(vmp.cb);
    ends.push_back($time);
    dv.wait_twice();
    ends.push_back($time);
    repeat (2) @(dv.vif.cb);
    ends.push_back($time);
    repeat (2) @(posedge dv.vif.clk);
    ends.push_back($time);
    // b1's rising edges are at 7, 17, 27, ...: each form waits two.
    if (ends.size() == 7 && ends[0] == 17 && ends[1] == 37 && ends[2] == 57
        && ends[3] == 77 && ends[4] == 97 && ends[5] == 117
        && ends[6] == 137)
      $display("PASS");
    else
      $display("FAIL %p", ends);
    $finish;
  end
endmodule


// ==== be_sv_class_extends_type_parameter ====
// IEEE 1800-2023 8.13, 8.25: a parameterized class may extend its own type
// parameter (a mixin); a property or method the base declares (x, twice)
// is found through that base when the class is specialized. A system task
// or function called there (`$bits`, `$sformatf`) is that system task or
// function, never a member the base might declare: a system_tf_identifier
// names no class member (5.6.3, 20.1). In mixin#(base_a), sum() == 3 + 4
// and sizes() == $bits(y) * 100 + the length of "3" (32 * 100 + 1); in
// mixin#(base_b), x is 10, so sum() == 14 and sizes() == 3202.
// (Vivado xsim 2025.2.1 prints PASS.)
class base_a;
  int x = 3;
  function int twice();
    return 2 * x;
  endfunction
endclass

class base_b;
  int x = 10;
  function int twice();
    return 2 * x;
  endfunction
endclass

class mixin #(type B = base_a) extends B;
  int y;
  function int sum();
    y = 4;
    return x + y;
  endfunction
  function int sizes();
    string s;
    s = $sformatf("%0d", x);
    return $bits(y) * 100 + s.len();
  endfunction
  function int doubled();
    return twice() + $bits(byte);
  endfunction
endclass

module be_sv_class_extends_type_parameter;
  mixin #(base_a) a;
  mixin #(base_b) b;
  initial begin
    a = new;
    b = new;
    if (a.sum() == 7 && a.sizes() == 3201 && a.doubled() == 14
        && b.sum() == 14 && b.sizes() == 3202 && b.doubled() == 28)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d", a.sum(), a.sizes(),
               a.doubled(), b.sum(), b.sizes(), b.doubled());
  end
endmodule


// ==== be_sv_enclosing_class_scoped_type ====
// IEEE 1800-2023 8.23 and 8.25.1: inside class W, `W::T` written with the
// class's unadorned name names T of the current specialization, as though
// written inside W. In W#(byte), `W::T v` is a byte: v = 5 and
// $bits(W::T) == 8. (Vivado xsim 2025.2.1 prints "5 8".)
class W_c7 #(type T = int);
  function string show();
    W_c7::T v;
    v = 5;
    return $sformatf("%0d %0d", v, $bits(W_c7::T));
  endfunction
endclass

module be_sv_enclosing_class_scoped_type;
  W_c7 #(byte) w;
  initial begin
    w = new;
    if (w.show() == "5 8") $display("PASS");
    else $display("FAIL %s", w.show());
  end
endmodule


// ==== be_sv_mailbox_parameterized_types ====
// IEEE 1800-2023 15.4, 15.4.9, 6.18, 8.3: a parameterized mailbox declared
// through a typedef (the 15.4.9 example), with a class element named
// directly ($unit, package and module classes) or through a type
// parameter, an enumeration or unpacked structure element, and an element
// of an array of mailboxes (7.4) are constructed, and their put, get, peek
// and try_get take arguments of the mailbox type.
// (Vivado xsim 2025.2.1 prints PASS.)
typedef struct { int a_c12; byte b_c13; } s_t;
typedef enum {R_c10, G_c9} c_t_c14;
class C_c8; int x; endclass
package p_c15; class D; int y; endclass endpackage
class W_c11 #(type T = int);
  mailbox #(T) m = new;
  task run(T v, output T o); m.put(v); m.get(o); endtask
endclass
module be_sv_mailbox_parameterized_types;
  class E; int z; endclass
  typedef mailbox #(string) s_mbox;
  s_mbox sm = new;
  mailbox #(int) mi = new;
  mailbox #(s_t) ms = new;
  mailbox #(c_t_c14) me = new;
  mailbox #(C_c8) mc = new;
  mailbox #(p_c15::D) md = new;
  mailbox #(E) mE = new;
  mailbox #(bit [7:0]) mq [2];
  W_c11 #(C_c8) w = new;
  string s; int i, n; s_t st; c_t_c14 e; bit [7:0] q;
  C_c8 c, c2, c3; p_c15::D d, d2; E x, x2;
  initial begin
    mq[1] = new;
    sm.put("hello"); sm.get(s);
    i = 5; mi.put(i); n = mi.try_get(i);
    st.a_c12 = 3; ms.put(st); ms.peek(st); ms.get(st);
    me.put(G_c9); me.get(e);
    c = new; c.x = 4; mc.put(c); mc.get(c2);
    d = new; d.y = 6; md.put(d); md.get(d2);
    x = new; x.z = 7; mE.put(x); mE.get(x2);
    w.run(c, c3);
    q = 8'h5a; mq[1].put(q); q = 0; mq[1].get(q);
    if (s == "hello" && i == 5 && n == 1 && st.a_c12 == 3 && e == G_c9
        && c2.x == 4 && d2.y == 6 && x2.z == 7 && c3 == c && q == 8'h5a)
      $display("PASS");
    else
      $display("FAIL %s %0d %0d %0d %0d %0d %0d %0d %0h", s, i, n, st.a_c12, e,
        c2.x, d2.y, x2.z, q);
    $finish;
  end
endmodule


// ==== be_sv_mailbox_put_conversions ====
// IEEE 1800-2023 15.4.9, 6.22.3, 13.5, 6.12.2, 8.15, 7.6: a message put
// into a parameterized mailbox is assigned to the mailbox type, so put
// takes any assignment compatible value: integral values of other widths
// (truncated), an enumeration value, a real value into an integral
// mailbox (rounded) and an integral one into a real mailbox, a derived
// class handle into a mailbox of its base, and a fixed-size array into a
// queue mailbox. get takes a variable of the mailbox type.
// (Vivado xsim 2025.2.1 prints PASS.)
typedef enum {R_c17, G_c16} c_t_c18;
typedef int iq_t [$];
class Base; int k; endclass
class Derived extends Base; endclass
module be_sv_mailbox_put_conversions;
  mailbox #(logic [11:0]) ml = new;
  mailbox #(int) mi = new;
  mailbox #(real) mr = new;
  mailbox #(iq_t) mq = new;
  mailbox #(Base) mb = new;
  int i, j, k; real r, r2; c_t_c18 e; int fa [3]; iq_t q2; logic [11:0] l, l2;
  Derived dv; Base b;
  initial begin
    i = 7; r = 2.5; e = G_c16; fa = '{1, 2, 3};
    ml.put(16'h1abc); ml.put(e);
    mi.put(r); mi.put(e);
    mr.put(i);
    mq.put(fa);
    dv = new; dv.k = 9; mb.put(dv);
    ml.get(l); ml.get(l2); mi.get(j); mi.get(k); mr.get(r2); mq.get(q2);
    mb.get(b);
    if (l == 12'habc && l2 == 1 && j == 3 && k == 1 && r2 == 7.0
        && q2.size() == 3 && q2[2] == 3 && b.k == 9 && b == dv)
      $display("PASS");
    else
      $display("FAIL %0h %0d %0d %0d %0.1f %0d %0d", l, l2, j, k, r2,
        q2.size(), b.k);
    $finish;
  end
endmodule


// ==== be_sv_sampled_class_property_procedural ====
// IEEE 1800-2023 16.5.1 and 16.9.3: in procedural code a sampled value
// function samples an object's property read through a static handle in the
// Preponed region; the clock of $rose and $fell is inferred from the
// procedure's event control. h.p rises at negedge 10 and falls at negedge
// 30, so $rose is true at posedge 15 only and $fell at posedge 35 only.
// $sampled(q.c) at each posedge is the count before that edge's
// nonblocking update: 0, 1, 2 at 5, 15, 25. (Vivado xsim 2025.2.1 prints
// rose t=15000, fell t=35000 and sampled = 0, 1, 2 at 5, 15, 25 ns.)
class C_c19;
  bit p;
  int c;
endclass

module be_sv_sampled_class_property_procedural;
  bit clk;
  C_c19 h = new;
  C_c19 q;
  int rose_count, fell_count, errors;
  time rose_at, fell_at;
  always #5 clk = !clk;
  initial begin
    q = new;
    @(negedge clk) h.p = 1;
    @(negedge clk);
    @(negedge clk) h.p = 0;
  end
  always @(posedge clk) q.c <= q.c + 1;
  always @(posedge clk) begin
    if ($rose(h.p)) begin rose_count++; rose_at = $time; end
    if ($fell(h.p)) begin fell_count++; fell_at = $time; end
  end
  always @(posedge clk) if ($time > 0 && $time < 30) begin
    automatic int s = $sampled(q.c);
    if (s != q.c || s != ($time - 5) / 10) errors++;
  end
  initial begin
    #60;
    if (rose_count == 1 && rose_at == 15 && fell_count == 1 && fell_at == 35
        && errors == 0)
      $display("PASS");
    else
      $display("FAIL rose=%0d@%0t fell=%0d@%0t errors=%0d",
        rose_count, rose_at, fell_count, fell_at, errors);
    $finish;
  end
endmodule


// ==== be_sv_wait_triggered_later ====
// IEEE 1800-2023 15.5.3: `wait (e.triggered)` blocks until the event is
// triggered; a trigger in a later time step changes the triggered state and
// resumes the waiting process (from an initial block, from a forked process,
// and through a class event property); `h.e.triggered` of a class event
// property also reads the state in an expression. (Vivado xsim 2025.2.1
// prints PASS.)
class be_wtl_box;
  event e;
endclass
module be_sv_wait_triggered_later;
  event a;
  int hits;
  be_wtl_box h = new;
  initial begin wait (a.triggered); hits += 1; end
  initial begin
    fork
      begin wait (a.triggered); hits += 10; end
    join_none
  end
  initial begin wait (h.e.triggered); hits += 100; end
  initial begin
    #1 ->a;
    #1 ->h.e;
    if (h.e.triggered) hits += 1000;
  end
  initial begin
    #5;
    if (hits == 1111)
      $display("PASS");
    else
      $display("FAIL hits=%0d", hits);
  end
endmodule


// ==== m45_sv_assoc_of_handles_methods ====
// IEEE 1800-2023 7.9.1, 7.9.3: num() and size() of an associative array of
// class handles that a property of another object holds (h.m.num()).
// Values verified on Vivado xsim 2025.2.1.
class item_c20; int v; endclass
class box; item_c20 m[int]; endclass
module top_c21;
  initial begin
    automatic box h = new;
    h.m[3] = new;
    h.m[5] = new;
    if (h.m.num() == 2 && h.m.size() == 2 && h.m.exists(5)) $display("PASS");
    else $display("FAIL num %0d", h.m.num());
  end
endmodule


// ==== m45_sv_class_dependent_member_select ====
// IEEE 1800-2023 8.25, 8.4, 7.2, 13.4, 12.7.3: a member selected from a
// value whose type a specialization decides is the member of the type
// that specialization binds: a property typed by a class type parameter
// (`e.v.a`, a structure; `en.v.id`, a class), a method result of that
// type (`en.get().id`), a member through a module's own type parameter
// (`E#(T) e; e.v.a`), a member inside the generic class's own method
// (`t.id`), a foreach loop variable over a class-indexed associative array
// (`k.id`), and `new` assigned to such a property (8.7: the target's
// class). The top module's own `V` (a typedef of another class) does not
// decide what `en.v = new(9)` constructs: the target's type does (8.7).
// Values verified on Vivado xsim 2025.2.1.
typedef struct { int a_c22; byte b_c23; } dms_u_t;
typedef struct packed { logic [3:0] a_c22; logic [7:0] b_c23; } dms_s_t;
class dms_node;
  int id;
  function new(int i = 0); id = i; endfunction
endclass
class dms_decoy;
  int id = 99;
  function new(int i = 0); endfunction
endclass
class dms_e #(type V = int);
  V v;
  function V get(); return v; endfunction
endclass
class dms_w #(type T = dms_node);
  T t;
  function int f(); return t.id; endfunction
endclass
class dms_holder;
  int m[dms_node];
endclass
module dms_inner #(type T = int) (output int r);
  dms_e #(T) e;
  initial begin
    e = new;
    e.v.a_c22 = 41;
    e.v.b_c23 = 2;
    r = e.v.a_c22 + e.v.b_c23;
  end
endmodule
module m45_sv_class_dependent_member_select;
  typedef dms_decoy V;
  dms_e #(dms_u_t) e;
  dms_e #(dms_s_t) es;
  dms_e #(dms_node) en;
  dms_w #() w;
  dms_holder h;
  int inner_r, sum, keyed;
  dms_inner #(dms_u_t) inner (inner_r);
  initial begin
    e = new; es = new; en = new; w = new; h = new;
    e.v.a_c22 = 7;
    e.v.b_c23 = 3;
    es.v.a_c22 = 4'h5;
    es.v.b_c23 = 8'h3c;
    en.v = new(9);
    w.t = new(13);
    h.m[en.v] = 5;
    h.m[w.t] = 6;
    en.v.id++;
    // The order of a class index is unspecified (7.8.4): an order-free sum.
    foreach (h.m[k]) keyed += k.id * h.m[k];
    sum = e.v.a_c22 + e.v.b_c23 + en.v.id + en.get().id + w.f();
    #1;
    if (e.v.a_c22 == 7 && e.v.b_c23 == 3 && es.v == 12'h53c && es.v.a_c22 == 4'h5
        && en.v.id == 10 && en.get().id == 10 && w.f() == 13
        && sum == 43 && inner_r == 43 && keyed == 128)
      $display("PASS");
    else
      $display("FAIL e.v.a=%0d e.v.b=%0d es.v=%h en.v.id=%0d get=%0d f=%0d sum=%0d inner=%0d keyed=%0d",
        e.v.a_c22, e.v.b_c23, es.v, en.v.id, en.get().id, w.f(), sum, inner_r, keyed);
  end
endmodule


// ==== m45_sv_class_extends_type_parameter_member ====
// IEEE 1800-2023 8.25, 8.13: a class whose base is its type parameter
// (`class C #(type T = B) extends T`) inherits the members of the class each
// specialization binds T to: through a handle, in its own body (bare and
// through `this`), static methods, and task calls written as statements.
// Vivado xsim 2025.2.1 prints PASS.
class B_c24;
  int b = 1;
  int log;
  function int get(); return 101; endfunction
  task t(int x); log = x + 1; endtask
  static function int s(); return 7; endfunction
endclass
class D_c26;
  int b = 2;
  int log;
  function int get(); return 205; endfunction
  task t(int x); log = x + 2; endtask
  static function int s(); return 9; endfunction
endclass
class C_c25 #(type T = B_c24) extends T;
  function int getb(); return b; endfunction
  function int getthisb(); return this.b; endfunction
  function int callget(); return get(); endfunction
  task callt(int x); t(x); endtask
endclass
module top_c27;
  C_c25 #(D_c26) c;
  C_c25 e;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    c = new;
    e = new;
    check("c.b", c.b, 2);
    check("c.get()", c.get(), 205);
    check("e.b", e.b, 1);
    check("e.get()", e.get(), 101);
    check("c.getb()", c.getb(), 2);
    check("c.getthisb()", c.getthisb(), 2);
    check("c.callget()", c.callget(), 205);
    check("e.getb()", e.getb(), 1);
    check("e.callget()", e.callget(), 101);
    check("c.s()", c.s(), 9);
    check("e.s()", e.s(), 7);
    c.t(10);
    check("c.t", c.log, 12);
    e.t(10);
    check("e.t", e.log, 11);
    c.callt(20);
    check("c.callt", c.log, 22);
    e.callt(20);
    check("e.callt", e.log, 21);
    if (errors == 0) $display("PASS");
  end
endmodule


// ==== m45_sv_class_property_reduction_signed ====
// IEEE 1800-2023 7.12.3, 11.8.1: an array reduction without a with clause
// has the element type, so `sum()` of a `byte` queue is a signed byte, of a
// container property of an object (`p.q.sum()`) as of an array named
// directly (F-K-SV69). A with clause whose expression is the iterator has
// the element type too. Vivado xsim 2025.2.1 agrees on every check but the
// two `with (item)` comparisons, where it prints 0; its xelab crashes on the
// `$bits` and `product()` lines, which 7.12.3 decides (an 8-bit result,
// 3100 mod 256 = 28).
class P_c28;
  byte q[$];
endclass
module top_c29;
  byte mq[$];
  P_c28 p;
  int i;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    p = new;
    mq = '{100, 31};
    p.q = '{100, 31};
    check("mq.sum()", mq.sum(), -125);
    check("p.q.sum()", p.q.sum(), -125);
    check("mq.sum() < 0", mq.sum() < 0, 1);
    check("p.q.sum() < 0", p.q.sum() < 0, 1);
    i = p.q.sum();
    check("i = p.q.sum()", i, -125);
    check("$bits(p.q.sum())", $bits(p.q.sum()), 8);
    check("p.q.product()", p.q.product(), 28);
    check("mq with (item) < 0", (mq.sum() with (item)) < 0, 1);
    check("p.q with (item) < 0", (p.q.sum() with (item)) < 0, 1);
    if ($sformatf("%0d", p.q.sum()) != "-125") begin
      $display("FAIL %%0d of p.q.sum()");
      errors++;
    end
    if (errors == 0) $display("PASS");
  end
endmodule


// ==== m45_sv_class_property_reduction_with ====
// IEEE 1800-2023 7.12.3: a reduction with a with clause reduces the with
// expression's values, with its type, the iterator an element: of a
// container property of an object (`p.q.sum() with (...)`, in a class
// method too) as of an array named directly (F-K-SV78). For q = {100, 31}
// of byte: `item - 8'sd1` is a signed byte (99 + 30 = 129 -> -127),
// `int'(item)` an int (131), `item > 50` one bit (1 + 0 = 1).
// Vivado xsim 2025.2.1 agrees on the `item > 50` lines and on
// `mq.sum() with (int'(item))`; it prints 129 for both `item - 8'sd1` lines
// (the context's width, not the with expression's type 7.12.3 names) and 0
// for `p.q.sum() with (int'(item))`, rejects `xor()` and `product()` with a
// with clause on a queue (XSIM 43-3980), and its kernel stops on
// `sum(x) with (int'(x) * 2)` and on `p.total()`.
class P_c30;
  byte q[$];
  function int total();
    return q.sum() with (int'(item));
  endfunction
  function int over();
    return q.sum() with (item > 50);
  endfunction
endclass
module top_c31;
  byte mq[$];
  P_c30 p;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    p = new;
    mq = '{100, 31};
    p.q = '{100, 31};
    check("mq with (item - 8'sd1)", mq.sum() with (item - 8'sd1), -127);
    check("p.q with (item - 8'sd1)", p.q.sum() with (item - 8'sd1), -127);
    check("mq with (int'(item))", mq.sum() with (int'(item)), 131);
    check("p.q with (int'(item))", p.q.sum() with (int'(item)), 131);
    check("mq with (item > 50)", mq.sum() with (item > 50), 1);
    check("p.q with (item > 50)", p.q.sum() with (item > 50), 1);
    check("p.q sum(x) with (int'(x) * 2)",
          p.q.sum(x) with (int'(x) * 2), 262);
    check("p.q xor with (item + 8'sd1)", p.q.xor() with (item + 8'sd1), 69);
    check("p.q product with (int'(item))",
          p.q.product() with (int'(item)), 3100);
    check("p.total()", p.total(), 131);
    check("p.over()", p.over(), 1);
    if (errors == 0) $display("PASS");
  end
endmodule


// ==== m45_sv_class_specialization_identities ====
// IEEE 1800-2023 8.25, 6.22.1: each specialization of a parameterized class
// has its own static properties; actuals that match name the same
// specialization (logic [3:0] and reg [3:0] are one type, bit [3:0] is
// another), #() names the default specialization (8.25.1), and a string
// default gives the same specialization as the equal explicit actual.
// 8.25, 6.18: a type actual specializes typedefs and variables declared in
// a method and in a block nested in it. 8.6, 8.10, 13.4.2: class methods,
// static ones included, have automatic lifetime, so an initialized local
// is initialized on every call. These replace the frontend class
// specializer's unit tests (owner Q-m45-25). Values verified on Vivado xsim
// 2025.2.1.
class Box #(type T = logic [3:0]);
  static int count;
endclass
class Named #(string FIELD = "config");
  static int count;
endclass
class Holder #(type T = int);
  function int local_widths();
    typedef T item_t;
    item_t x;
    begin
      item_t y;
      return $bits(x) * 100 + $bits(y);
    end
  endfunction
  function int bump();
    int calls = 0;
    calls++;
    return calls;
  endfunction
  static function int static_bump();
    int calls = 0;
    calls++;
    return calls;
  endfunction
  function int factorial(int n);
    int rest;
    if (n <= 1) return 1;
    rest = factorial(n - 1);
    return n * rest;
  endfunction
endclass
module top_c32;
  int failures;
  Holder #(bit [4:0]) h5 = new;
  Holder hd = new;
  initial begin
    Box #(logic [3:0])::count = 5;
    if (Box #(reg [3:0])::count != 5) failures++;
    if (Box #()::count != 5) failures++;
    if (Box #(bit [3:0])::count != 0) failures++;
    Named #()::count = 3;
    if (Named #("config")::count != 3) failures++;
    if (Named #("other")::count != 0) failures++;
    if (h5.local_widths() != 505) failures++;
    if (hd.local_widths() != 3232) failures++;
    void'(h5.bump());
    if (h5.bump() != 1) failures++;
    void'(Holder #(bit [4:0])::static_bump());
    if (Holder #(bit [4:0])::static_bump() != 1) failures++;
    if (h5.factorial(5) != 120) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== m45_sv_class_type_operator ====
// IEEE 1800-2023 6.18, 6.23, 8.25: in a parameterized class, `typedef
// type(x) t;` and a property `var type(x) q;` take the type of x in each
// specialization: byte in C#(byte), int in the default C. Values verified on
// Vivado xsim 2025.2.1.
class C_c33 #(type T = int);
  T x;
  typedef type(x) t;
  t p;
  var type(x) q;
endclass
module top_c34;
  int failures;
  initial begin
    static C_c33 #(byte) c = new;
    static C_c33 d = new;
    c.p = -1;
    c.q = 8'sh7f;
    d.p = 70000;
    d.q = -70000;
    if (c.p != -1 || $bits(c.p) != 8 || c.q != 127 || $bits(c.q) != 8) failures++;
    if (d.p != 70000 || $bits(d.p) != 32 || d.q != -70000 || $bits(d.q) != 32) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== m45_sv_dependent_static_call ====
// IEEE 1800-2023 8.23, 8.25.1, 8.13: `T::f()` with T a type parameter calls
// the static member f of the class T's actual binds: an inherited member
// (m1 from base_m), another class (m2), and a parameterized class
// specialization whose member reads its own parameter (gen #(5): N = 5).
// Values verified on Vivado xsim 2025.2.1.
class base_m;
  static function int make(); return 42; endfunction
endclass
class m1 extends base_m;
  static function string type_name(); return "m1"; endfunction
endclass
class m2;
  static function int make(); return 7; endfunction
  static function string type_name(); return "m2"; endfunction
endclass
class gen #(int N = 1);
  static function int make(); return N * 10; endfunction
  static function string type_name(); return "gen"; endfunction
endclass
class user #(type T = m1);
  static function int run(); return T::make(); endfunction
  static function string nm(); return {"<", T::type_name(), ">"}; endfunction
endclass
module top_c35;
  int failures;
  initial begin
    if (user#(m1)::run() != 42 || user#(m1)::nm() != "<m1>") failures++;
    if (user#(m2)::run() != 7 || user#(m2)::nm() != "<m2>") failures++;
    if (user#(gen#(5))::run() != 50 || user#(gen#(5))::nm() != "<gen>")
      failures++;
    if (user#()::run() != 42) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== m45_sv_function_result_member_scope ====
// IEEE 1800-2023 7.2, 13.4.1, 23.9, 26.3, 27.3: a member selected from a
// plain function call's result is a member of the type the function is
// declared with, resolved where the function is declared: a package
// function imported by name whose structure type the caller does not
// import (`mk().v`), a function of the compilation unit (`cu().w`), and the
// module's own function (`f().a`). (A generate block's function of the
// same name, which hides it there, is checked at compile by
// analysis_errors/m45_sv_generate_function_result_no_member.sv; lowering
// it is found item F-K-SV75.) Values verified on Vivado xsim 2025.2.1.
package fsc_pkg;
  typedef struct { int v; byte k; } fsc_s_t;
  function fsc_s_t mk(int i);
    mk.v = i; mk.k = 8'(i + 1);
  endfunction
endpackage
typedef struct packed { logic [7:0] w_c36; logic [7:0] z_c37; } fsc_cu_t;
function fsc_cu_t cu();
  cu.w_c36 = 8'h21; cu.z_c37 = 8'h43;
endfunction
module m45_sv_function_result_member_scope;
  import fsc_pkg::mk;
  typedef struct { int a; } fsc_a_t;
  function fsc_a_t f(); f.a = 3; endfunction
  int r_mk, r_k, r_cu, r_mod;
  initial begin
    r_mk = mk(40).v;
    r_k = mk(40).k;
    r_cu = cu().w_c36 + cu().z_c37;
    r_mod = f().a;
    #1;
    if (r_mk == 40 && r_k == 41 && r_cu == 'h64 && r_mod == 3)
      $display("PASS");
    else
      $display("FAIL mk=%0d k=%0d cu=%0d mod=%0d", r_mk, r_k, r_cu, r_mod);
  end
endmodule


// ==== m45_sv_function_result_member_select ====
// IEEE 1800-2023 7.2, 13.4, 8.4: a function returning a structure returns
// its value, and a member is selected from the call's result (`f().a`):
// packed and unpacked structures, a nested member (`f().in.x`), from a
// module function and from a class method (F-K-SV71); a class method
// returning an unpacked structure (`return v;`, F-K-SV72). Values verified
// on Vivado xsim 2025.2.1; the sum is unsigned (11.8.2), so the byte -2
// zero-extends to 254. Each selection calls its function once (13.4.1):
// `calls` counts the calls of fc(), whose result `fc().in.x` selects from;
// an unpacked member (`fu().in`) is a whole structure value.
typedef struct packed { logic [3:0] a_c38; logic [7:0] b_c39; } frm_p_t;
typedef struct { int x_c40; byte y_c41; } frm_in_t;
typedef struct { int a_c38; frm_in_t in; } frm_u_t;
class frm_k;
  frm_u_t v;
  frm_p_t p;
  function frm_u_t get(); return v; endfunction
  function frm_p_t getp(); return p; endfunction
endclass
module m45_sv_function_result_member_select;
  frm_p_t gp;
  frm_u_t gu, t, s;
  frm_k k;
  int sum, calls, w;
  frm_in_t whole;
  function frm_p_t fp(); return gp; endfunction
  function frm_u_t fc(); calls++; return gu; endfunction
  function frm_u_t fu(); return gu; endfunction
  initial begin
    gp = '{a_c38: 4'h3, b_c39: 8'h21};
    gu.a_c38 = 5; gu.in.x_c40 = 6; gu.in.y_c41 = -2;
    k = new;
    k.v.a_c38 = 11; k.v.in.x_c40 = 12; k.v.in.y_c41 = 3;
    k.p = '{a_c38: 4'h9, b_c39: 8'h7e};
    t = fu();
    s = k.get();
    w = fc().in.x_c40 + fc().a_c38;
    whole = fu().in;
    sum = fp().a_c38 + fu().a_c38 + fu().in.x_c40 + fu().in.y_c41 + k.get().a_c38
        + k.get().in.x_c40 + k.getp().a_c38 + k.getp().b_c39;
    if (fp().a_c38 == 4'h3 && fp().b_c39 == 8'h21 && fu().a_c38 == 5 && fu().in.x_c40 == 6
        && fu().in.y_c41 == -2 && t.in.x_c40 == 6 && s.a_c38 == 11 && s.in.y_c41 == 3
        && k.get().in.x_c40 == 12 && k.getp().a_c38 == 4'h9 && k.getp().b_c39 == 8'h7e
        && sum == 426 && calls == 2 && w == 11 && whole.x_c40 == 6
        && whole.y_c41 == -2)
      $display("PASS");
    else
      $display("FAIL fp.a=%0d fu.a=%0d fu.in.x=%0d fu.in.y=%0d s.a=%0d get.in.x=%0d getp.a=%0d getp.b=%0d sum=%0d calls=%0d w=%0d whole.x=%0d",
        fp().a_c38, fu().a_c38, fu().in.x_c40, fu().in.y_c41, s.a_c38, k.get().in.x_c40, k.getp().a_c38,
        k.getp().b_c39, sum, calls, w, whole.x_c40);
  end
endmodule


// ==== m45_sv_param_class_scoped_enum ====
// IEEE 1800-2023 8.25.1, 8.23, 6.19.5, 12.7.3: an enumeration typedef of a
// class with parameters, selected through a specialization
// (`C#(8)::level_t`), keeps its literals and methods, and the loop variable
// of `foreach (c.by_level[k])` over a property indexed by that typedef has
// the typedef's type in the module, which does not see the class's names
// (F-K-SV49). Confirmed on Vivado xsim 2025.2.1.
class C_c42 #(parameter int W = 4);
  typedef enum {LOW, MID, HIGH} level_t;
  level_t lv = MID;
  int by_level[level_t];
  bit [W-1:0] width_mark;
endclass

module top_c43;
  initial begin
    static C_c42#(8) c = new;
    C_c42#(8)::level_t x;
    string seen;
    x = c.lv.next();
    c.by_level[C_c42#(8)::LOW] = 6;
    c.by_level[C_c42#(8)::HIGH] = 5;
    foreach (c.by_level[k])
      seen = {seen, $sformatf("%s=%0d ", k.name(), c.by_level[k])};
    seen = {seen, $sformatf("X%s P%s N%0d W%0d", x.name(), c.lv.prev().name(),
        c.by_level.num(), $bits(c.width_mark))};
    $display("%s", seen);
    if (seen == "LOW=6 HIGH=5 XHIGH PLOW N2 W8")
      $display("PASS");
    else
      $display("FAIL");
  end
endmodule


// ==== m45_sv_return_assignment_pattern ====
// IEEE 1800-2023 10.9, 13.4.1: an assignment pattern in a return statement
// takes the function's return type from that assignment-like context, with
// members that are not constants: a compilation-unit function's packed
// structure, a module function's packed structure and packed array
// (`default:`), an unpacked structure, and a class method's packed
// structure. Values verified on Vivado xsim 2025.2.1.
typedef struct packed { logic [7:0] w_c44; logic [7:0] z_c45; } rap_cu_t;
function automatic rap_cu_t rap_cu(logic [7:0] v);
  return '{w_c44: v, z_c45: v + 8'h01};
endfunction
module m45_sv_return_assignment_pattern;
  typedef struct packed { logic [7:0] w_c44; logic [7:0] z_c45; } m_t;
  typedef logic [3:0][7:0] arr_t;
  typedef struct { int a; string s; } u_t;
  class K;
    int base = 40;
    function m_t get(); return '{w_c44: base[7:0], z_c45: base[7:0] + 8'd2}; endfunction
  endclass
  logic [7:0] v = 8'h11;
  function m_t mf(); return '{w_c44: v, z_c45: v + 8'h11}; endfunction
  function arr_t af(); return '{0: v, default: 8'h5a}; endfunction
  function u_t uf(int n); return '{a: n * 2, s: "x"}; endfunction
  initial begin
    K k;
    m_t m, c;
    rap_cu_t u;
    arr_t a;
    u_t r;
    #1;
    k = new;
    u = rap_cu(v);
    m = mf();
    a = af();
    r = uf(21);
    c = k.get();
    if (u == 16'h1112 && m == 16'h1122 && a == 32'h5a5a5a11 && r.a == 42
        && r.s == "x" && c == 16'h282a)
      $display("PASS");
    else
      $display("FAIL u=%h m=%h a=%h r.a=%0d r.s=%s c=%h", u, m, a, r.a, r.s, c);
  end
endmodule
