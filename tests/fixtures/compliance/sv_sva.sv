// fsim: top=be_sv_release_variable_no_event top=sv_released_variable_keeps_value top=top top=top_c1 top=top_c2 top=top_c3 top=sv_string_methods_and_updates top=sv_sva_kernel_sampled_assertions top=sv_sva_kernel_sampled_procedural top=sv_sva_recursive_properties top=sv_sva_sequence_endpoints top=top_c4 top=top_c5 top=top_c6 top=top_c7 top=be_r5_sv_unpacked_struct_packed_member_bits top=top_c8 top=be_sv_virtual_interface_nested_instance_call
// SPDX-License-Identifier: Apache-2.0
// Topic file: 18 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== be_sv_release_variable_no_event ====
// IEEE 1800-2023 10.6.2: a released variable keeps its forced value until the
// next procedural assignment, so releasing it changes no value; an event
// control waits for a value change (9.4.2), so `@(v)` is not resumed by the
// release. (Vivado xsim 2025.2.1 prints PASS.)
module be_sv_release_variable_no_event;
  logic [3:0] v = 4'h3;
  int wakes;
  always @(v) wakes += 1;
  initial begin
    #1 v = 4'h7;
    #1 force v = 4'h9;
    #1 release v;
    #1 v = 4'h1;
    #1;
    if (wakes == 3 && v == 4'h1)
      $display("PASS");
    else
      $display("FAIL wakes=%0d v=%0d", wakes, v);
  end
endmodule


// ==== sv_released_variable_keeps_value ====
// IEEE 1800-2023 10.6.2: a released variable that no continuous assignment
// drives keeps its forced value until its next procedural assignment; writes
// made while the force is in effect are lost.
module sv_released_variable_keeps_value;
  logic [3:0] v, w;
  logic c = 0;
  logic [3:0] d = 4'd2;
  bit ok = 1;
  always @(posedge c) w = d;
  initial begin
    v = 1; w = 0;
    #1 force v = 5; force w = 6;
    #1 v = 9; d = 4'd11; c = 1;
    #1 c = 0; release v; release w;
    #0 if (v !== 4'd5 || w !== 4'd6) begin
      $display("FAIL release v=%0d w=%0d", v, w);
      ok = 0;
    end
    #1 v = 3; d = 4'd12; c = 1;
    #1 if (v !== 4'd3 || w !== 4'd12) begin
      $display("FAIL assign v=%0d w=%0d", v, w);
      ok = 0;
    end
    if (ok) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_sformatf_array_queries ====
// IEEE 1800-2023 21.3.3, 7.5.2, 7.9.1-7.9.7, 7.10.2, 7.12.3, 20.8.1,
// 21.2.1.3: the array query and reduction methods that return integral
// values are ordinary $sformatf / $sformat arguments. exists, first, last,
// next and prev return int; size and num return int; a reduction returns
// the element type, or the with expression's type; $clog2 returns an
// integer. Each call assigns its result; %d pads to the value's size. The
// receiver may be a hierarchical reference to a container of an interface
// or a child instance elaborated after this process (23.6).
interface query_ifc;
  int iq[$] = '{1, 2, 3};
  int ia[int] = '{2: 20};
endinterface

module query_child;
  int cq[$] = '{4, 5};
endmodule

module top;
  query_ifc i();
  query_child c();
  int a[int];
  string sa[string];
  int q[$];
  int m[$];
  int d[];
  byte bq[$];
  string r;
  int k;
  int k2;
  int failures;

  function string query(int key);
    return $sformatf("%0d", a.exists(key));
  endfunction

  task automatic check(string label, string got, string expected);
    if (got != expected) begin
      $display("FAIL %s: got '%s' expected '%s'", label, got, expected);
      failures++;
    end
  endtask

  initial begin
    a[3] = 30;
    a[7] = 70;
    sa["x"] = "y";
    q = '{1, 2, 3};
    m = '{7, 3, 11};
    d = new[4];
    d[1] = 5;
    d[3] = 2;
    bq = '{100, 100, 100};
    k = 3;

    r = "unset"; r = $sformatf("e=%0d", a.exists(k));
    check("exists", r, "e=1");
    r = "unset"; r = $sformatf("e=%0d", a.exists(3) + 0);
    check("exists+0", r, "e=1");
    r = "unset"; r = $sformatf("e=%0d", a.exists(5));
    check("exists missing", r, "e=0");
    r = "unset"; r = $sformatf("e=%0d", sa.exists("x"));
    check("string exists", r, "e=1");
    r = "unset"; r = $sformatf("[%d]", a.exists(k));
    check("exists padding", r, "[          1]");
    r = "unset"; r = $sformatf("n=%0d s=%0d q=%0d d=%0d sa=%0d",
      a.num(), a.size(), q.size(), d.size(), sa.exists("x"));
    check("mixed", r, "n=2 s=2 q=3 d=4 sa=1");

    k2 = 0;
    r = "unset"; r = $sformatf("%0d", a.first(k2));
    check("first", $sformatf("%s:%0d", r, k2), "1:3");
    r = "unset"; r = $sformatf("%0d", a.last(k2));
    check("last", $sformatf("%s:%0d", r, k2), "1:7");
    r = "unset"; r = $sformatf("%0d", a.prev(k2));
    check("prev", $sformatf("%s:%0d", r, k2), "1:3");
    r = "unset"; r = $sformatf("%0d", a.next(k2));
    check("next", $sformatf("%s:%0d", r, k2), "1:7");
    r = "unset"; r = $sformatf("%0d", a.next(k2));
    check("next at end", $sformatf("%s:%0d", r, k2), "0:7");

    r = "unset"; r = $sformatf("%0d %0d %0d", q.sum(), q.product(), d.sum());
    check("sum product", r, "6 6 7");
    r = "unset"; r = $sformatf("%0d %0d %0d", m.and(), m.or(), m.xor());
    check("and or xor", r, "3 15 15");
    r = "unset"; r = $sformatf("%0d", q.sum() with (item * 2));
    check("sum with", r, "12");
    r = "unset"; r = $sformatf("%0d", q.sum() with (item.index));
    check("sum with index", r, "3");
    r = "unset"; r = $sformatf("[%d]", bq.sum());
    check("byte sum", r, "[  44]");
    r = "unset"; r = $sformatf("%0d", bq.sum() with (int'(item)));
    check("byte sum widened", r, "300");

    r = "unset"; r = $sformatf("%0d %0d", $unsigned(a.exists(k)),
      $clog2(q.size()));
    check("system functions", r, "1 2");
    r = "unset"; $sformat(r, "%0d/%0d/%0d", a.exists(k), q.sum(), a.next(k));
    check("$sformat", r, "1/6/1");
    check("function", {query(3), query(4)}, "10");
    r = "unset"; r = $sformatf("%0d %0d %0d %0d", i.iq.size(), c.cq.size(),
      i.ia.exists(2), i.iq.sum());
    check("hierarchical receivers", r, "3 2 1 6");

    if (failures == 0) begin
      $display("PASS");
    end
  end
endmodule


// ==== sv_shortreal_function_return ====
// IEEE 1800-2023 13.4.1, 6.12.1, 6.12.2: a function's return value is
// assigned to its declared return type, so a shortreal value returned from
// a real function converts to real (and a real value returned from a
// shortreal function rounds to shortreal), whether it is a shortreal
// parameter, local parameter or variable. Expected values follow from the
// LRM (shortreal 0.25, 0.5, 0.75 and 0.1 rounded to IEEE 754 single);
// not verified on a commercial simulator.
module top_c1;
  localparam shortreal P = 0.25;
  parameter shortreal Q = 0.5;
  shortreal v = 0.75;
  real r = 0.1;
  function real from_local(); return P; endfunction
  function real from_parameter(); return Q; endfunction
  function real from_variable(); return v; endfunction
  function shortreal narrowed(); return r; endfunction
  initial begin
    #0;
    if (from_local() == 0.25 && from_parameter() == 0.5
        && from_variable() == 0.75 && narrowed() == shortreal'(0.1))
      $display("PASS");
    else
      $display("FAIL %0.9f %0.9f %0.9f %0.9f", from_local(),
        from_parameter(), from_variable(), narrowed());
  end
endmodule


// ==== sv_static_sparse_arrays ====
// IEEE 1800-2023 7.4, 8.9, 8.25: a fixed-size unpacked array has every
// element its declaration gives it, whatever its size. A static property of
// a class, of each specialization of a parameterized class, a package
// variable and a module variable here have 16M elements each; an element
// never written reads as its type's default (6.8 Table 6-7: 0 for int, X
// for logic), and the written ones keep their values.
package p;
  int big[16777216];
  logic [7:0] wide[0:16777215];
endpackage

module top_c2;
  class K;
    static int big[16777216];
    static function void put(int index, int value);
      big[index] = value;
    endfunction
  endclass

  class Q #(int W = 8);
    static logic [W-1:0] big[16777216];
  endclass

  int big[16777216];
  int failures;
  int sum;

  initial begin
    K::big[5] = 7;
    K::put(16777215, 9);
    K::big[3] += 2;
    Q#(8)::big[1] = 8'hA5;
    Q#(4)::big[1] = 4'h3;
    p::big[16777215] = 11;
    p::wide[0] = 8'h5A;
    big[16777215] = 13;
    big[0] = big[16777215] + 1;
    for (int i = 0; i < 4; i++) sum += K::big[i] + K::big[i + 4];
    if (K::big[5] != 7 || K::big[16777215] != 9 || K::big[3] != 2
        || K::big[100] != 0 || sum != 9)
      failures++;
    if (Q#(8)::big[1] !== 8'hA5 || Q#(4)::big[1] !== 4'h3
        || Q#(8)::big[2] !== 8'hxx || Q#(4)::big[16777215] !== 4'hx)
      failures++;
    if (p::big[16777215] != 11 || p::big[1] != 0 || p::wide[0] !== 8'h5A
        || p::wide[1] !== 8'hxx)
      failures++;
    if (big[16777215] != 13 || big[0] != 14 || big[12345] != 0)
      failures++;
    if ($size(K::big) != 16777216 || $size(big) != 16777216)
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== bf_sv_string_function_inout_wide ====
// IEEE 1800-2023 13.5.2 (inout arguments are copied back on return): a
// function returning string with an inout 128-bit argument passes the
// formal's final value back at each call (audit r23 F2: the copy-back read
// an unwritten frame register and failed).
package p5;
  function automatic string fs(inout logic [127:0] x, input logic [127:0] y);
    x = x + y;
    return $sformatf("%h", x[15:0]);
  endfunction
endpackage

module top_c3;
  import p5::*;
  logic [127:0] a = 128'h10, b = 128'h3;
  string s1, s2;
  initial begin
    s1 = fs(a, b);
    if (s1 != "0013" || a != 128'h13) $fatal(1, "first call %s %h", s1, a);
    s2 = fs(a, b);
    if (s2 != "0016" || a != 128'h16) $fatal(1, "second call %s %h", s2, a);
    $display("PASS");
  end
endmodule


// ==== sv_string_methods_and_updates ====
// IEEE 1800-2017 8.10: class methods that return a string; 11.4.1:
// compound assignments and increments of unpacked array elements selected
// by variable indices; 8.21: a virtual method called through a pure
// virtual prototype runs the object's override.
module sv_string_methods_and_updates;
  virtual class shape;
    pure virtual function int sides();
    function string kind();
      return sides() == 3 ? "triangle" : "polygon";
    endfunction
  endclass

  class triangle extends shape;
    virtual function int sides();
      return 3;
    endfunction
  endclass

  class label;
    string text;
    function new(string t);
      text = t;
    endfunction
    function string get();
      return text;
    endfunction
  endclass

  int histogram[4];
  int grid[2][3];
  int index;
  int failures = 0;
  shape s;
  triangle t;
  label l;

  initial begin
    t = new;
    s = t;
    l = new("name");
    if (s.sides() != 3) failures++;
    if (l.get() != "name") failures++;
    if ({l.get(), "!"} != "name!") failures++;
    index = 2;
    histogram[index] += 5;
    histogram[index]++;
    grid[1][index] += 4;
    grid[index - 2][0]++;
    if (histogram[2] != 6 || grid[1][2] != 4 || grid[0][0] != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_sva_kernel_sampled_assertions ====
// IEEE 1800-2023 16.5.1, 16.9.3, 16.14.1: concurrent assertions whose
// sampled value functions read signals another process writes. clk rises at
// 5, 15, ..., 195 (ticks k = 1..20); at each falling edge cyc counts and a,
// b, c, d take bits of its old value j, so the samples at tick k >= 2 are
// those of j = k - 2: a = j[0], b = j[1], c = j[2] ^ j[0], d = j[3] (all 0
// at tick 1). The attempts of a_past_rose start where a is 1 (odd k >= 3)
// and need b two ticks back and a rise of c at k + 1:
//   k = 3, 7, 11, 15, 19: b at k - 1 is 0;
//   k = 5, 13: c is 1 at both k and k + 1 (no rise);
//   k = 9, 17: c is 0 at k + 1;
// so all 9 attempts fail. a_change holds at every tick: d changes only at
// k = 10 and 18, where a falls.
module sv_sva_kernel_sampled_assertions;
  logic clk = 0;
  always #5 clk = ~clk;
  logic a = 0, b = 0, c = 0, d = 0;
  int cyc = 0;
  int n_past_rose = 0, n_change = 0;
  always @(negedge clk) begin
    cyc <= cyc + 1;
    a <= cyc[0];
    b <= cyc[1];
    c <= cyc[2] ^ cyc[0];
    d <= cyc[3];
  end
  a_past_rose: assert property (@(posedge clk) a |=> $past(b, 2) && $rose(c))
  else
    n_past_rose++;
  a_change: assert property (@(posedge clk) $stable(d) || $fell(a) || $changed(b))
  else
    n_change++;
  initial begin
    #198;
    if (n_past_rose == 9 && n_change == 0)
      $display("PASS");
    else
      $display("FAIL past_rose %0d change %0d", n_past_rose, n_change);
    $finish;
  end
endmodule


// ==== sv_sva_kernel_sampled_procedural ====
// IEEE 1800-2023 16.5.1, 16.9.3: procedural sampled value functions of
// signals other processes write. clk rises at 5, 15, ..., 55 (ticks k = 1..6)
// and falls at 10, ..., 60 (m = 1..6). cnt counts the rising edges (it is k
// after tick k); a takes cnt[0] at each falling edge, so its samples at the
// ticks are 0, 1, 0, 1, 0, 1. At tick k:
//   $sampled(cnt) = k - 1; $past(cnt) = k - 2 (0 before tick 2);
//   $past(cnt, 2) = k - 3 (0 before tick 3);
//   $rose(a) at k = 2, 4, 6; $fell(a) at k = 3, 5; $stable(a) at k = 1 only
//   (the default before the first tick is a's initial 0); $changed(a) at
//   k >= 2.
// At a falling edge m (no tick of the clock), the Preponed value m differs
// from the last tick's sample m - 1, so $stable(cnt) is 0, and $past(cnt) is
// that last sample, m - 1.
module sv_sva_kernel_sampled_procedural;
  logic clk = 0;
  logic [3:0] cnt = 0;
  logic a = 0;
  int errors = 0, ticks = 0, between = 0;
  always #5 clk = ~clk;
  always @(posedge clk) cnt <= cnt + 1;
  always @(negedge clk) a <= cnt[0];
  always @(posedge clk) begin
    ticks++;
    if ($sampled(cnt) != ticks - 1) errors++;
    if ($past(cnt, 1, , @(posedge clk)) != (ticks >= 2 ? ticks - 2 : 0)) errors++;
    if ($past(cnt, 2, , @(posedge clk)) != (ticks >= 3 ? ticks - 3 : 0)) errors++;
    if ($rose(a, @(posedge clk)) !== (ticks >= 2 && ticks % 2 == 0)) errors++;
    if ($fell(a, @(posedge clk)) !== (ticks >= 3 && ticks % 2 == 1)) errors++;
    if ($stable(a, @(posedge clk)) !== (ticks == 1)) errors++;
    if ($changed(a, @(posedge clk)) !== (ticks >= 2)) errors++;
  end
  always @(negedge clk) begin
    between++;
    if ($stable(cnt, @(posedge clk)) !== 1'b0) errors++;
    if ($past(cnt, 1, , @(posedge clk)) != between - 1) errors++;
  end
  initial begin
    #62;
    if (errors == 0 && ticks == 6 && between == 6)
      $display("PASS");
    else
      $display("FAIL errors %0d ticks %0d between %0d", errors, ticks, between);
    $finish;
  end
endmodule


// ==== sv_sva_recursive_properties ====
// IEEE 1800-2023 16.12.17, F.7: recursive and mutually recursive
// properties, with formal arguments passed through, a local variable formal
// argument that each recursive instance binds anew, and the abort operators
// inside a recursive property.
// clk rises at 5, 15, ..., 95, so each assertion has 10 attempts. c falls
// at 50 and d rises at 30:
//   prop_always(a): never fails;
//   prop_always(c): every attempt fails at 55 or at its own start (10);
//   prop_weak_until(c, d): every attempt passes, at 35 or at its start (10);
//   fibonacci(0, 1, 5, fib) from the attempt at 5 checks fib at 5..45 (no
//     failure); against a signal that differs at 45 it fails once;
//   check_phase1/check_phase2 alternate, and check_phase1 needs c: every
//     attempt reaches check_phase1 at or after 55 (10 failures);
//   p3/p4 hold while b stays 0: no attempt is aborted (no failure).
module sv_sva_recursive_properties;
  logic clk = 0, a = 1, b = 0, c = 1, d = 0, abort = 0, start = 1;
  int fib = 0, fib_next = 1;
  int n_always, n_always_c, n_until_pass, n_until_fail, n_fib, n_fib_bad;
  int n_phase, n_abort;
  always #5 clk = ~clk;
  initial #50 c = 0;
  initial #30 d = 1;
  initial #10 start = 0;
  always @(posedge clk) begin
    fib <= fib_next;
    fib_next <= fib + fib_next;
  end
  property prop_always(p);
    p and (1'b1 |=> prop_always(p));
  endproperty
  property prop_weak_until(p, q);
    q or (p and (1'b1 |=> prop_weak_until(p, q)));
  endproperty
  property fibonacci(local input int x, y, n, int fib_sig);
    (n > 0) |-> ((fib_sig == x) and (1'b1 |=> fibonacci(y, x + y, n - 1, fib_sig)));
  endproperty
  property check_phase1;
    a |-> (c and (1'b1 |=> check_phase2));
  endproperty
  property check_phase2;
    a |-> (1'b1 and (1'b1 |=> check_phase1));
  endproperty
  property p3(p, bit bb, ab);
    p and (1'b1 |=> p4(p, bb, ab));
  endproperty
  property p4(p, bit bb, ab);
    accept_on(bb) reject_on(ab) p3(p, bb, ab);
  endproperty
  a_always: assert property (@(posedge clk) prop_always(a)) else n_always++;
  a_always_c: assert property (@(posedge clk) prop_always(c)) else n_always_c++;
  a_until: assert property (@(posedge clk) prop_weak_until(c, d))
    n_until_pass++;
  else
    n_until_fail++;
  a_fib: assert property (@(posedge clk) start |-> fibonacci(0, 1, 5, fib))
  else
    n_fib++;
  a_fib_bad: assert property (@(posedge clk)
      start |-> fibonacci(0, 1, 7, fib + (fib == 3 ? 1 : 0)))
  else
    n_fib_bad++;
  a_phase: assert property (@(posedge clk) check_phase1) else n_phase++;
  a_abort: assert property (@(posedge clk) p3(a, b, abort)) else n_abort++;
  initial begin
    #100;
    if (n_always == 0 && n_always_c == 10 && n_until_pass == 10
        && n_until_fail == 0 && n_fib == 0 && n_fib_bad == 1 && n_phase == 10
        && n_abort == 0)
      $display("PASS");
    else
      $display("FAIL always %0d always_c %0d until %0d/%0d fib %0d fib_bad %0d phase %0d abort %0d",
        n_always, n_always_c, n_until_pass, n_until_fail, n_fib, n_fib_bad,
        n_phase, n_abort);
    $finish;
  end
endmodule


// ==== sv_sva_sequence_endpoints ====
// IEEE 1800-2023 9.4.2.4, 16.13.5, 16.13.6, F.6.1: the end point of a
// sequence read through triggered and matched, waited on with wait and @.
//   - s.triggered is true in the time step in which s matches;
//   - s.matched at a destination clock tick is true when s matched at an
//     earlier time step with no destination tick in between (F.6.1);
//   - an unclocked sequence takes the clock of the context it is read in;
//   - a sequence instance as the actual of another (`s2(s1(a))`);
//   - a generate block's sequence that hides the module's `s` has its own
//     end point (23.9);
//   - a procedural event control on a sequence instance, with an event
//     expression or an expression as its actual (`@(se(posedge clk))`,
//     `@(s1c(a))`), and `wait (s1c(a).triggered)`; a function call in an
//     event control stays an expression (`@(f(a, clk))`).
// clk rises at 5, 15, ..., 95; clk2 at 7, 21, 35, 49, 63, 77, 91. Every
// operand is 1, so s = @clk a ##1 b matches at 15, 25, ..., 95:
//   s.triggered at clk: 15..95 (9);
//   s.matched at clk2: 21, 35, 49, 63, 77, 91 (6);
//   s.matched at clk: the match of the previous tick, 25..95 (8);
//   s2(s1(a)) = a ##1 b ##1 c: 25..95 (8);
//   unclocked u = a ##1 b read at clk: 15..95 (9);
//   the generate block's s = @clk a: 5..95 (10), and its procedures'
//     wait (s.triggered) and @s, which see the block's s: 5;
//   wait (s.triggered) resumes at 15, @s at 15 and then 25;
//   @(se(posedge clk)) at 15 and then 25, @(s1c(a)) at 15,
//   wait (s1c(a).triggered) at 15, @(f(a, clk)) when a & clk rises: 5.
module sv_sva_sequence_endpoints;
  logic clk = 0, clk2 = 0, a = 1, b = 1, c = 1;
  always #5 clk = ~clk;
  always #7 clk2 = ~clk2;
  int n_triggered, n_matched, n_matched_same, n_nested, n_unclocked, n_gen;
  time t_wait, t_at, t_at_next;
  sequence s;
    @(posedge clk) a ##1 b;
  endsequence
  sequence u;
    a ##1 b;
  endsequence
  sequence s1(x);
    x ##1 b;
  endsequence
  sequence s2(y);
    y ##1 c;
  endsequence
  sequence se(event ev);
    @(ev) a ##1 b;
  endsequence
  sequence s1c(x);
    @(posedge clk) x ##1 b;
  endsequence
  function automatic logic f(logic x, logic y);
    return x & y;
  endfunction
  time t_se, t_se_next, t_s1c, t_wait_inst, t_f, t_gen_wait, t_gen_at;
  cover property (@(posedge clk) s.triggered) n_triggered++;
  cover property (@(posedge clk2) s.matched) n_matched++;
  cover property (@(posedge clk) s.matched) n_matched_same++;
  cover property (@(posedge clk) s2(s1(a)).triggered) n_nested++;
  cover property (@(posedge clk) u.triggered) n_unclocked++;
  generate
    if (1) begin : g
      sequence s;
        @(posedge clk) a;
      endsequence
      cover property (@(posedge clk) s.triggered) n_gen++;
      initial begin
        wait (s.triggered);
        t_gen_wait = $time;
      end
      initial begin
        @s;
        t_gen_at = $time;
      end
    end
  endgenerate
  initial begin
    wait (s.triggered);
    t_wait = $time;
  end
  initial begin
    @s;
    t_at = $time;
    @s;
    t_at_next = $time;
  end
  initial begin
    @(se(posedge clk));
    t_se = $time;
    @(se(posedge clk));
    t_se_next = $time;
  end
  initial begin
    @(s1c(a));
    t_s1c = $time;
  end
  initial begin
    wait (s1c(a).triggered);
    t_wait_inst = $time;
  end
  initial begin
    @(f(a, clk));
    t_f = $time;
  end
  initial begin
    #100;
    if (n_triggered == 9 && n_matched == 6 && n_matched_same == 8
        && n_nested == 8 && n_unclocked == 9 && n_gen == 10 && t_wait == 15
        && t_at == 15 && t_at_next == 25 && t_se == 15 && t_se_next == 25
        && t_s1c == 15 && t_wait_inst == 15 && t_f == 5 && t_gen_wait == 5
        && t_gen_at == 5)
      $display("PASS");
    else
      $display("FAIL triggered %0d matched %0d matched_same %0d nested %0d unclocked %0d gen %0d wait %0t at %0t next %0t se %0t %0t s1c %0t wait_inst %0t f %0t gen_wait %0t gen_at %0t",
        n_triggered, n_matched, n_matched_same, n_nested, n_unclocked, n_gen,
        t_wait, t_at, t_at_next, t_se, t_se_next, t_s1c, t_wait_inst, t_f,
        t_gen_wait, t_gen_at);
    $finish;
  end
endmodule


// ==== m45_sv_type_operator_exact ====
// IEEE 1800-2023 6.23: `var type(e) v;` declares v with the type of e, in a
// module and in a procedural block (A.2.8): an associative array (7.8), an
// element of a fixed-size array (7.4.6) and a structure member (7.2), and a
// fixed-size array over an associative type (7.4.2). Values verified on
// Vivado xsim 2025.2.1.
module top_c4;
  typedef struct { int a; bit [3:0] b; } s_t;
  s_t s;
  int aa[byte];
  int arr [3][5];
  bit [3:0] nib;
  var type(aa) copy;
  var type(arr[0]) row;
  var type(s.b) sb;
  var type(nib) n;
  var type(aa) pair [2];
  int failures;
  initial begin
    var type(aa) local_copy;
    var type(s.a) local_a;
    aa[-1] = 3;
    aa[8'sd5] = 4;
    copy = aa;
    local_copy = aa;
    pair[1] = aa;
    local_a = -7;
    n = 4'hf;
    if ($bits(n) != 4 || n != 4'hf) failures++;
    if ($size(row) != 5 || $bits(sb) != 4 || $bits(local_a) != 32) failures++;
    if (copy[-1] != 3 || local_copy[5] != 4 || copy.num() != 2) failures++;
    if (pair[1].num() != 2 || pair[0].num() != 0 || local_a != -7) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_type_owner_context_specializations_batch57 ====

interface owner_context_if #(parameter type T = logic);
  T payload;
endinterface

module owner_context_parent #(parameter int W = 1);
  typedef struct packed {
    logic [W-1:0] field;
    bit valid;
  } payload_t;

  owner_context_if #(.T(payload_t)) bus();
  logic [W-1:0] source;

  always_comb begin
    bus.payload.field = source;
    bus.payload.valid = 1'b1;
  end

  initial begin
    source = {1'b1, {(W-1){1'b0}}};
    #1;
    if ($bits(bus.payload) != W + 1
        || bus.payload.field !== {1'b1, {(W-1){1'b0}}}
        || bus.payload.valid !== 1'b1) begin
      $fatal(1, "type owner specialization mismatch for W=%0d", W);
    end
  end

  if (W > 0) begin : g_owner_context
    owner_context_if #(.T(payload_t)) generated_bus();
    logic [W-1:0] generated_source;

    always_comb begin
      generated_bus.payload.field = generated_source;
      generated_bus.payload.valid = 1'b1;
    end

    initial begin
      generated_source = {1'b1, {(W-1){1'b0}}};
      #1;
      if ($bits(generated_bus.payload) != W + 1
          || generated_bus.payload.field !== {1'b1, {(W-1){1'b0}}}
          || generated_bus.payload.valid !== 1'b1) begin
        $fatal(1, "generated type owner specialization mismatch for W=%0d", W);
      end
    end
  end
endmodule

module top_c5;
  owner_context_parent #(.W(3)) narrow();
  owner_context_parent #(.W(7)) wide();

  initial begin
    #2;
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_type_parameter_packed_member_dimension_20261126 ====
// IEEE 1800-2023 7.4.1, 7.2.1, 6.20.3: a packed structure member `U [1:0] p`
// over a module type parameter U is a packed array of two U elements: with
// U = logic [2:0], `s.p[1]` selects bits [5:3] of p and a write of an
// element replaces exactly those bits. Expected values from the LRM and
// Vivado xsim 2025.2.1.
module m #(type U = logic [3:0]) (output int failures);
  typedef struct packed {
    U [1:0] p;
    logic q;
  } s_t;
  s_t s;
  U [1:0] w;
  initial begin
    failures = 0;
    s = 7'h55;
    if (s.p != 6'h2a || s.p[1] != 3'h5 || s.p[0] != 3'h2 || s.q != 1'b1) begin
      $display("FAIL read p=%h p1=%h p0=%h q=%b", s.p, s.p[1], s.p[0], s.q);
      failures++;
    end
    s = '0;
    s.p[1] = 4'hA;
    if (s.p != 6'h10 || s != 7'h20) begin
      $display("FAIL element write p=%h s=%h", s.p, s);
      failures++;
    end
    s.p[0] = 3'h7;
    if (s.p != 6'h17 || $bits(s) != 7) begin
      $display("FAIL second write p=%h bits=%0d", s.p, $bits(s));
      failures++;
    end
    w = 6'h21;
    w[1] = 3'h5;
    if (w != 6'h29) begin
      $display("FAIL variable w=%h", w);
      failures++;
    end
  end
endmodule

module top_c6;
  int failures;
  m #(.U(logic [2:0])) u (failures);
  initial begin
    #1;
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== m45_sv_typedef_type_operator ====
// IEEE 1800-2023 6.18, 6.23: `typedef type(e) t;` declares t as the type of
// the expression e: int, logic [7:0], and the 16-bit type of y + 16'h0
// (11.6.1). Values verified on Vivado xsim 2025.2.1.
module top_c7;
  int x;
  logic [7:0] y;
  typedef type(x) tx;
  typedef type(y) ty;
  typedef type(y + 16'h0) tw;
  tx a;
  ty b;
  tw c;
  int failures;
  initial begin
    a = -5;
    b = 8'hA5;
    c = 16'hBEEF;
    if (a != -5 || b != 8'hA5 || c != 16'hBEEF) failures++;
    if ($bits(tx) != 32 || $bits(ty) != 8 || $bits(tw) != 16) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== be_r5_sv_unpacked_struct_packed_member_bits ====
// IEEE 1800-2023 7.2, 7.2.1, 7.4, 10.4: a member of a packed structure
// member of an unpacked structure element (`a[1].x.y`) selects bits of
// that member; blocking and nonblocking writes and reads leave the rest of
// the element alone (gate BE R5, F-BE-H6-UPKMEM). Vivado xsim 2025.2.1
// prints PASS.
module be_r5_sv_unpacked_struct_packed_member_bits;
  typedef struct packed { logic [3:0] y; logic [3:0] z; } inner_t;
  typedef struct { inner_t x; int k; } outer_t;
  outer_t a [2];
  initial begin
    a[0].x = 8'h00;
    a[1].x = 8'h00;
    a[1].x.y = 4'h5;
    a[1].x.z = 4'ha;
    a[0].k = 7;
    a[0].x.z <= 4'hc;
    a[0].x.y = 4'h3;
    #1;
    if (a[1].x === 8'h5a && a[1].x.y === 4'h5 && a[0].k == 7
        && a[0].x === 8'h3c && a[0].x.z === 4'hc && a[1].k == 0)
      $display("PASS");
    else
      $display("FAIL a1.x=%h a0.x=%h", a[1].x, a[0].x);
  end
endmodule


// ==== be_r5_sv_virtual_interface_method_receiver ====
// IEEE 1800-2023 25.9, 25.3: a task or function called through a virtual
// interface handle (`vif.t()`, `vif.f()`) runs on the interface instance
// the handle designates, and one called on a nested instance through it
// (`vif.sub.t()`, `vif.sub.f()`) on that instance's nested instance. The
// handle designates b1; b0 and its nested instance are untouched. Elaboration
// finds the handle and the nested instance from the call's record, never by
// splitting the receiver's text (gate BE R5). (Vivado xsim 2025.2.1 runs
// `vif.sub.t(3)` on b0.sub: "FAIL 15 100 '{17,0,0,0} 7 1003"; recorded as
// X-BE-R5-VICALL.)
interface sub_if;
  int n;
  function int f(int a); return a + n; endfunction
  task t(int a); n += a; endtask
endinterface
interface bus_if;
  int n;
  sub_if sub();
  function int f(int a); return a * 2 + n; endfunction
  task t(int a); n += a; endtask
endinterface
module top_c8;
  bus_if b0();
  bus_if b1();
  virtual bus_if vif;
  int r[4];
  initial begin
    b0.n = 100; b1.n = 10; b0.sub.n = 1000; b1.sub.n = 7;
    vif = b1;
    vif.t(5);
    r[0] = vif.f(1);
    vif.sub.t(3);
    r[1] = vif.sub.f(2);
    void'(vif.f(4));
    void'(vif.sub.f(4));
    if (b1.n == 15 && b0.n == 100 && r[0] == 17 && b1.sub.n == 10
        && b0.sub.n == 1000 && r[1] == 12)
      $display("PASS");
    else
      $display("FAIL %0d %0d %p %0d %0d", b1.n, b0.n, r, b1.sub.n, b0.sub.n);
  end
endmodule


// ==== be_sv_virtual_interface_nested_instance_call ====
// IEEE 1800-2023 25.3, 25.9: v1.sub.f() calls the function of the interface
// instance `sub` inside the instance the virtual interface designates: it
// runs in that nested instance (its parameter N = 5, its own v, and the
// name c.w of the instance nested in it, 23.6), not in the outer one.
// o1.sub: v = 11, c.w = 30000 -> 30511; o2.sub: v = 22, c.w = 40000 ->
// 40522; the task form likewise. Each instance is designated by its own
// handle. Vivado xsim 2025.2.1 disagrees (X-BE-02): it runs every v*.sub
// call on o1.sub.
interface cellif;
  int w;
endinterface

interface leaf #(parameter int N = 1);
  int v;
  cellif c();
  function int f();
    return N * 100 + v + c.w;
  endfunction
  task t(output int r);
    r = N * 1000 + v + c.w;
  endtask
endinterface

interface outer;
  int v;
  leaf #(.N(5)) sub();
endinterface

module be_sv_virtual_interface_nested_instance_call;
  outer o1();
  outer o2();
  virtual outer v1, v2;
  int r1, r2, t1, t2;
  initial begin
    o1.v = 99;
    o2.v = 98;
    o1.sub.v = 11;
    o2.sub.v = 22;
    o1.sub.c.w = 30000;
    o2.sub.c.w = 40000;
    v1 = o1;
    v2 = o2;
    r1 = v1.sub.f();
    v1.sub.t(t1);
    r2 = v2.sub.f();
    v2.sub.t(t2);
    if (r1 == 30511 && r2 == 40522 && t1 == 35011 && t2 == 45022) $display("PASS");
    else $display("FAIL r1=%0d r2=%0d t1=%0d t2=%0d", r1, r2, t1, t2);
    $finish;
  end
endmodule
