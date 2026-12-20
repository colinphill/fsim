// fsim: top=be_sv_alias_generate_outer top=sv_array_method_sort_keyed_large top=sv_array_sizes_and_methods top=top top=top_c1 top=top_c2 top=top_c3 top=top_c4 top=top_c5 top=top_c6 top=top_c7 top=sv_block_labels_and_class_parameters top=top_c8 top=top_c9 top=top_c10 top=top_c11 top=top_c12 top=top_c13 top=top_c14 top=top_c16
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== be_sv_alias_generate_outer ====
// IEEE 1800-2023 10.11, 23.9: an alias in a generate block may name nets of
// the enclosing module; they become the same net as the block's own. The
// generate block's `x` is joined with the module's `b`, itself joined with
// `a`, which is the concatenation {c, d}. (Vivado xsim 2025.2.1 prints PASS.)
module be_sv_alias_generate_outer;
  wire [3:0] a, b;
  wire [1:0] c, d;
  alias a = {c, d};
  alias b = a;
  generate
    if (1) begin : g
      wire [3:0] x;
      alias x = b;
    end
  endgenerate
  assign c = 2'b10;
  assign d = 2'b01;
  initial begin
    #1;
    if (a === 4'b1001 && b === 4'b1001 && g.x === 4'b1001)
      $display("PASS");
    else
      $display("FAIL a=%b b=%b x=%b", a, b, g.x);
  end
endmodule


// ==== sv_array_method_sort_keyed_large ====
// IEEE 1800-2023 7.12.2: sort() and rsort() with a with expression order
// the elements by the expression's value with the iterator bound to each
// element, ascending for sort and descending for rsort; the elements
// themselves are only reordered. Large arrays check the order of every
// adjacent pair and that each value keeps its count; small arrays check
// hand-derived orders (no two keys equal, as 7.12.2 does not fix the order
// of equal keys).
module sv_array_method_sort_keyed_large;
  int failures;

  task automatic check_int(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic check_str(input string what, input string got, input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\" want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  task automatic check_real(input string what, input real got, input real want);
    if (got != want) begin
      $display("FAIL %s: got %f want %f", what, got, want);
      failures++;
    end
  endtask

  // Element values are (i * 7919) % 1000; counts[v] is how often v occurs
  // before the sort less how often after.
  task automatic counts_zero(input string what, input int counts[1000]);
    int wrong;
    wrong = 0;
    foreach (counts[v]) if (counts[v] != 0) wrong++;
    check_int({what, " counts"}, wrong, 0);
  endtask

  task automatic large_fixed();
    int a[4096];
    int counts[1000];
    int unordered;
    foreach (a[i]) begin
      a[i] = (i * 7919) % 1000;
      counts[a[i]]++;
    end
    a.sort() with (item % 7);
    unordered = 0;
    for (int i = 0; i + 1 < 4096; i++)
      if (a[i] % 7 > a[i + 1] % 7) unordered++;
    check_int("fixed sort order", unordered, 0);
    foreach (a[i]) counts[a[i]]--;
    counts_zero("fixed sort", counts);
    // The smallest key is 0 and the largest 6.
    check_int("fixed sort first key", a[0] % 7, 0);
    check_int("fixed sort last key", a[4095] % 7, 6);
  endtask

  task automatic large_queue();
    int q[$];
    int counts[1000];
    int unordered;
    // 2500 elements: the last run of each merge pass is a partial one.
    for (int i = 0; i < 2500; i++) begin
      q.push_back((i * 7919) % 1000);
      counts[q[i]]++;
    end
    q.rsort() with ((item * 37) % 101);
    unordered = 0;
    for (int i = 0; i + 1 < q.size(); i++)
      if ((q[i] * 37) % 101 < (q[i + 1] * 37) % 101) unordered++;
    check_int("queue rsort order", unordered, 0);
    check_int("queue rsort size", q.size(), 2500);
    foreach (q[i]) counts[q[i]]--;
    counts_zero("queue rsort", counts);
  endtask

  task automatic large_text_key();
    string s[$];
    int counts[1000];
    int unordered;
    for (int i = 0; i < 1500; i++) begin
      s.push_back($sformatf("%0d", (i * 7919) % 1000));
      counts[s[i].atoi()]++;
    end
    // Strings compare lexicographically (6.16); substr past the end of a
    // shorter string is "" (6.16.8).
    s.rsort() with (item.substr(1, 2));
    unordered = 0;
    for (int i = 0; i + 1 < s.size(); i++)
      if (s[i].substr(1, 2) < s[i + 1].substr(1, 2)) unordered++;
    check_int("text key order", unordered, 0);
    check_int("text key size", s.size(), 1500);
    foreach (s[i]) counts[s[i].atoi()]--;
    counts_zero("text key", counts);
  endtask

  task automatic large_wide_key();
    int q[$];
    int counts[1000];
    int unordered;
    for (int i = 0; i < 1200; i++) begin
      q.push_back((i * 7919) % 1000);
      counts[q[i]]++;
    end
    // A 100-bit key whose order is that of item % 11.
    q.sort() with (100'(item % 11) << 80);
    unordered = 0;
    for (int i = 0; i + 1 < q.size(); i++)
      if (q[i] % 11 > q[i + 1] % 11) unordered++;
    check_int("wide key order", unordered, 0);
    foreach (q[i]) counts[q[i]]--;
    counts_zero("wide key", counts);
  endtask

  task automatic small_arrays();
    int d[] = '{12, 7, 30, 4, 25, 18};
    int e[] = '{12, 7, 30, 4, 25, 18};
    int f[5] = '{3, -8, 5, -1, 2};
    string w[$] = '{"pear", "fig", "apple", "banana"};
    real r[$] = '{1.5, -2.25, 0.5, 3.0};
    string t[$] = '{"b3", "a9", "c1", "d5"};
    int none[$];
    int one[$] = '{4};
    int two[$] = '{5, 6};
    // Keys of item % 10: 2 7 0 4 5 8.
    d.sort() with (item % 10);
    check_int("d 0", d[0], 30);
    check_int("d 1", d[1], 12);
    check_int("d 2", d[2], 4);
    check_int("d 3", d[3], 25);
    check_int("d 4", d[4], 7);
    check_int("d 5", d[5], 18);
    e.rsort() with (item % 10);
    check_int("e 0", e[0], 18);
    check_int("e 1", e[1], 7);
    check_int("e 2", e[2], 25);
    check_int("e 3", e[3], 4);
    check_int("e 4", e[4], 12);
    check_int("e 5", e[5], 30);
    // Keys of item * item: 9 64 25 1 4.
    f.sort() with (item * item);
    check_int("f sort 0", f[0], -1);
    check_int("f sort 1", f[1], 2);
    check_int("f sort 2", f[2], 3);
    check_int("f sort 3", f[3], 5);
    check_int("f sort 4", f[4], -8);
    f.rsort() with (item * item);
    check_int("f rsort 0", f[0], -8);
    check_int("f rsort 1", f[1], 5);
    check_int("f rsort 2", f[2], 3);
    check_int("f rsort 3", f[3], 2);
    check_int("f rsort 4", f[4], -1);
    // Lengths 4 3 5 6.
    w.sort() with (item.len());
    check_str("w sort 0", w[0], "fig");
    check_str("w sort 1", w[1], "pear");
    check_str("w sort 2", w[2], "apple");
    check_str("w sort 3", w[3], "banana");
    w.rsort() with (item.len());
    check_str("w rsort 0", w[0], "banana");
    check_str("w rsort 1", w[1], "apple");
    check_str("w rsort 2", w[2], "pear");
    check_str("w rsort 3", w[3], "fig");
    // Real keys of item * item: 2.25 5.0625 0.25 9.0.
    r.sort() with (item * item);
    check_real("r sort 0", r[0], 0.5);
    check_real("r sort 1", r[1], 1.5);
    check_real("r sort 2", r[2], -2.25);
    check_real("r sort 3", r[3], 3.0);
    r.rsort() with (item * item);
    check_real("r rsort 0", r[0], 3.0);
    check_real("r rsort 1", r[1], -2.25);
    check_real("r rsort 2", r[2], 1.5);
    check_real("r rsort 3", r[3], 0.5);
    // Text keys "3" "9" "1" "5".
    t.sort() with (item.substr(1, 1));
    check_str("t sort 0", t[0], "c1");
    check_str("t sort 1", t[1], "b3");
    check_str("t sort 2", t[2], "d5");
    check_str("t sort 3", t[3], "a9");
    t.rsort() with (item.substr(1, 1));
    check_str("t rsort 0", t[0], "a9");
    check_str("t rsort 1", t[1], "d5");
    check_str("t rsort 2", t[2], "b3");
    check_str("t rsort 3", t[3], "c1");
    none.sort() with (item % 3);
    check_int("none size", none.size(), 0);
    one.rsort() with (item % 3);
    check_int("one size", one.size(), 1);
    check_int("one 0", one[0], 4);
    // Keys of item % 3: 2 0.
    two.sort() with (item % 3);
    check_int("two 0", two[0], 6);
    check_int("two 1", two[1], 5);
    two.rsort() with (item % 3);
    check_int("two rsort 0", two[0], 5);
    check_int("two rsort 1", two[1], 6);
  endtask

  initial begin
    small_arrays();
    large_fixed();
    large_queue();
    large_text_key();
    large_wide_key();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_array_sizes_and_methods ====
// IEEE 1800-2017 7.4.2: an unpacked dimension given by a constant size
// expression; 7.8.1: wildcard associative-array indices; 7.12 and 13.4.1:
// built-in array methods called without parentheses; 14.4: `#1step`;
// 20.8.1: $clog2 of a run-time value; 8.25: a parameter of a class
// specialization read through a handle.
module sv_array_sizes_and_methods;
  timeunit 1ns; timeprecision 1ns;
  localparam N = 3;
  localparam W = 2;

  class holder #(parameter int depth = 12);
  endclass

  logic [7:0] stages[N + 1];
  int counts[2 ** W];
  int sparse[*];
  int values[];
  holder #(34) h;
  int failures = 0;
  integer x;

  initial begin
    foreach (stages[i]) stages[i] = i;
    if ($size(stages) != 4 || stages[3] != 3) failures++;
    counts[3] = 5;
    if ($size(counts) != 4 || counts[3] != 5) failures++;
    sparse[5] = 1;
    sparse[1000] = 2;
    if (sparse.num() != 2 || sparse[1000] != 2) failures++;
    values = new[3];
    values[0] = 3; values[1] = 1; values[2] = 2;
    values.sort;
    if (values[0] != 1 || values[2] != 3) failures++;
    values.reverse;
    if (values[0] != 3) failures++;
    values.delete;
    if (values.size() != 0) failures++;
    x = 1025;
    if ($clog2(x) != 11) failures++;
    x = 0;
    if ($clog2(x) != 0) failures++;
    h = new;
    if (h.depth != 34) failures++;
    #1step;
    if ($time != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== be1_sv_clocking_drive_per_instance ====
// IEEE 1800-2023 14.3, 14.16, 23.3.2, 27.4: each instance (including array
// elements and loop-generate iterations) has its own clocking block, whose
// inout clockvar drives write that instance's signal only.
module drv #(parameter int V = 0) (input logic clk, output logic [7:0] bus);
  clocking cb @(posedge clk);
    inout bus;
  endclocking
  initial begin
    @(cb);
    cb.bus <= 8'(V);
    @(cb);
    @(cb);
  end
endmodule

module top;
  logic clk = 0;
  always #5 clk = ~clk;
  wire [7:0] b0, b1;
  wire [7:0] ba [2];
  wire [7:0] bg [2];
  drv #(.V(11)) u0 (.clk(clk), .bus(b0));
  drv #(.V(22)) u1 (.clk(clk), .bus(b1));
  drv #(.V(33)) ua [1:0] (.clk(clk), .bus({ba[1], ba[0]}));
  for (genvar i = 0; i < 2; i++) begin : g
    drv #(.V(40 + i)) ug (.clk(clk), .bus(bg[i]));
  end
  initial begin
    #40;
    if (b0 === 8'd11 && b1 === 8'd22 && ba[0] === 8'd33 && ba[1] === 8'd33
        && bg[0] === 8'd40 && bg[1] === 8'd41)
      $display("PASS");
    else
      $display("FAIL: %0d %0d %0d %0d %0d %0d", b0, b1, ba[0], ba[1],
        bg[0], bg[1]);
    $finish;
  end
endmodule


// ==== be1_sv_default_pattern_large_automatic ====
// IEEE 1800-2023 10.9.1: '{default: v} sets every element of an unpacked
// array; a large automatic array keeps a design of ordinary size (one fill
// loop, the value evaluated per element as before), and keyed members
// interleave with the defaulted runs.
module top_c1;
  int n;
  function int g(); n++; return n; endfunction
  task automatic f();
    int a[1 << 20] = '{default: 7};
    int b[40] = '{3: 50, default: g()};
    if (a[0] == 7 && a[(1 << 20) - 1] == 7 && b[0] == 1 && b[2] == 3
        && b[3] == 50 && b[4] == 4 && b[39] == 39 && n == 39)
      $display("PASS");
    else $display("FAIL %0d %0d %0d %0d n=%0d", a[0], b[2], b[3], b[4], n);
  endtask
  initial f();
endmodule


// ==== be1_sv_fixed_string_array_out_of_range ====
// IEEE 1800-2023 7.4.6: reading a fixed-size string array with an index
// outside its bounds returns "" and writing one does nothing.
// Values verified on Vivado xsim 2025.2.1.
module top_c2;
  string s[3];
  int k = 5;
  initial begin
    s[0] = "a";
    s[k] = "z";
    if (s[k] == "" && s[0] == "a" && s[1] == "" && s[2] == "") $display("PASS");
    else $display("FAIL [%s] %s", s[k], s[0]);
  end
endmodule


// ==== be1_sv_generate_transparent_else_scope ====
// A nested generate under an unnamed else (transparent, IEEE 1800-2023
// 27.5) inside a named block sees the named block's declarations (27.6).
module top_c3;
  localparam int P = 1;
  if (P == 1) begin : a
    wire [7:0] w = 8'h5a;
    if (P == 0) begin : b
      initial $display("FAIL: wrong branch");
    end else if (P == 1) begin : c
      wire [7:0] v = w;
      initial #1 begin
        if (v === 8'h5a) $display("PASS");
        else $display("FAIL: v=%h", v);
      end
    end
  end
endmodule


// ==== be1_sv_reduction_with_index_type ====
// IEEE 1800-2023 7.12.3, 7.12.4: a reduction with a with clause returns the
// type of the with expression; item.index is int, so summing the indices of
// a byte array is 0+1+...+255 = 32640, not a byte.
// (Vivado xsim 2025.2.1 truncates to byte: -128.)
module top_c4;
  byte a[256];
  initial begin
    int s;
    s = a.sum() with (item.index);
    if (s == 32640 && a.sum() with (int'(item) + 1) == 256) $display("PASS");
    else $display("FAIL %0d", s);
  end
endmodule


// ==== be1_sv_sort_with_item_index ====
// IEEE 1800-2023 7.12.2, 7.12.4: sort()/rsort() with a key that reads
// item.index order by each element's original index (a fixed-size array's
// declared index).
// Queue values verified on Vivado xsim 2025.2.1 (its kernel aborts on the
// fixed-size case).
module top_c5;
  // An equality operand takes a typed pattern (10.9: an untyped '{...} needs
  // an assignment-like context).
  typedef int int_queue_t[$];
  int q[$] = '{3, 1, 2};
  int a[2:4] = '{5, 9, 1};
  initial begin
    bit ok;
    ok = 1;
    q.sort() with (item.index);
    ok &= q == int_queue_t'{3, 1, 2};
    q.rsort() with (item.index);
    ok &= q == int_queue_t'{2, 1, 3};
    a.rsort() with (item.index);
    ok &= a[2] == 1 && a[3] == 9 && a[4] == 5;
    a.sort() with (-item);
    ok &= a[2] == 9 && a[3] == 5 && a[4] == 1;
    if (ok) $display("PASS");
    else $display("FAIL %p %p", q, a);
  end
endmodule


// ==== be1_sv_string_array_reshape ====
// IEEE 1800-2023 7.6: unpacked arrays of equivalent element types and the
// same element count are assignable whatever their bounds; string elements
// copy left bound to left bound.
// Values verified on Vivado xsim 2025.2.1.
module top_c6;
  string t[1:3];
  string s[3];
  initial begin
    s[0] = "a"; s[1] = "b"; s[2] = "c";
    t = s;
    if (t[1] == "a" && t[2] == "b" && t[3] == "c") $display("PASS");
    else $display("FAIL %s %s %s", t[1], t[2], t[3]);
  end
endmodule


// ==== be2_sv_hierarchical_names_per_occurrence ====
// IEEE 1800-2023 23.6, 23.8, 27.6: hierarchical names resolve through the
// instance and generate block tree. Each instance, each element of an array
// of instances and each loop generate iteration has its own objects.
module leaf #(parameter int ID = 0) ();
  logic [7:0] v;
  initial v = 8'(ID);
  // Upward: `mid.w` names the enclosing instance's object (23.8).
  logic [7:0] up;
  always @* up = mid.w;
endmodule

module mid #(parameter int BASE = 0) ();
  logic [7:0] w;
  initial w = 8'(BASE + 100);
  leaf #(.ID(BASE + 1)) a ();
  leaf #(.ID(BASE + 2)) arr [0:1] ();
  for (genvar i = 0; i < 2; i++) begin : g
    logic [7:0] e;
    initial e = 8'(BASE + 10 + i);
    if (i == 1) begin : inner
      logic [7:0] deep;
      initial deep = 8'(BASE + 50);
    end
  end
endmodule

module top_c7;
  mid #(.BASE(0)) m0 ();
  mid #(.BASE(200)) m1 ();
  initial begin
    #1;
    if (m0.a.v === 8'd1 && m1.a.v === 8'd201
        && m0.arr[0].v === 8'd2 && m0.arr[1].v === 8'd2
        && m1.arr[1].v === 8'd202
        && m0.g[0].e === 8'd10 && m0.g[1].e === 8'd11
        && m1.g[0].e === 8'd210 && m1.g[1].e === 8'd211
        && m0.g[1].inner.deep === 8'd50 && m1.g[1].inner.deep === 8'd250
        && $root.top_c7.m1.w === 8'd300 && top_c7.m0.w === 8'd100
        && m0.a.up === 8'd100 && m1.arr[0].up === 8'd44)
      $display("PASS");
    else
      $display("FAIL: %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
        m0.a.v, m1.a.v, m0.arr[0].v, m1.arr[1].v, m0.g[0].e, m1.g[1].e,
        m0.g[1].inner.deep, m1.g[1].inner.deep, $root.top_c7.m1.w, top_c7.m0.w,
        m0.a.up, m1.arr[0].up);
  end
endmodule


// ==== sv_block_labels_and_class_parameters ====
// IEEE 1800-2017 9.3.5: statement labels on sequential and parallel blocks,
// matched by their end labels; 8.25: a class whose parameter has no default
// is legal while it is not specialized.
module sv_block_labels_and_class_parameters;
  class box #(int N = 1);
    int value = N;
  endclass

  class unused #(int M);
  endclass

  box b;
  int failures = 0;
  int a, c;

  initial begin
    seq: begin
      a = 1;
    end: seq
    par: fork
      c = 2;
    join: par
    b = new;
    if (a != 1 || c != 2 || b.value != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== m45_sv_class_held_containers_scoped_enum ====
// IEEE 1800-2023 7.12.1, 7.4, 7.8, 8.4: the array locator methods of a
// queue held by an object (`st.q.find_index with (...)`, F-K-SV47) and a
// string element of a container held by an object (`st.names[7] = "seven"`,
// F-K-SV48). IEEE 1800-2023 8.23, 26.3, 6.19.5: a typedef of a class of a
// package named `pkg::C::t`, with its enumeration methods and as an
// associative index type (F-K-SV49). Values verified on Vivado xsim
// 2025.2.1.
package scoped_pkg;
  class store;
    typedef enum {LOW, MID, HIGH} level_t;
    int q[$];
    string names[int];
    string sq[$];
    string fixed_names[2];
    int by_level[level_t];
  endclass
endpackage
module top_c8;
  string seen;
  initial begin
    static scoped_pkg::store st = new;
    static scoped_pkg::store::level_t v = scoped_pkg::store::HIGH;
    scoped_pkg::store::level_t w;
    int r[$];
    int m[$];
    st.q = '{3, 8, 1, 8};
    r = st.q.find_index with (item == 8);
    seen = {seen, $sformatf("K%0d,%0d ", r[0], r[1])};
    r = st.q.find with (item > 2);
    seen = {seen, $sformatf("F%0d:%0d ", r.size(), r[0])};
    m = st.q.min();
    seen = {seen, $sformatf("M%0d ", m[0])};
    st.names[7] = "seven";
    st.sq.push_back("a");
    st.sq[0] = "x";
    st.fixed_names[1] = "one";
    seen = {seen, $sformatf("N%s,%s,%s ", st.names[7], st.sq[0], st.fixed_names[1])};
    w = v.prev();
    seen = {seen, $sformatf("E%s,%s,%0d ", v.name(), w.name(), v.num())};
    st.by_level[scoped_pkg::store::HIGH] = 5;
    st.by_level[scoped_pkg::store::LOW] = 6;
    foreach (st.by_level[k]) begin
      w = k;
      seen = {seen, $sformatf("L%s=%0d ", w.name(), st.by_level[k])};
    end
    if (seen == "K1,3 F3:3 M1 Nseven,x,one EHIGH,MID,3 LLOW=6 LHIGH=5 ")
      $display("PASS");
    else
      $display("FAIL seen '%s'", seen);
  end
endmodule


// ==== sv_class_array_parameter_method ====
// IEEE 1800-2023 8.25, 6.20.2: an unpacked array value parameter of a class
// holds its actual's elements in each specialization; a method indexes it
// with a constant index.
module top_c9;
  class A #(int VALS[3] = '{1, 2, 3});
    function int last();
      return VALS[2];
    endfunction
  endclass

  int failures;

  initial begin
    static A #('{4, 5, 6}) a = new;
    static A d = new;
    if (a.last() != 6)
      failures++;
    if (d.last() != 3)
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_array_parameter_variable_index ====
// IEEE 1800-2023 8.25, 7.4.6, 10.9.1, 12.7.3: inside a method, an unpacked
// array value parameter of a class indexed by a variable reads the
// specialization's element, and foreach iterates its elements. A
// positional pattern fills elements from the left bound: VALS[0:2] of
// A #('{4, 5, 6}) holds 4, 5, 6; R[2:0] of '{7, 8, 9} holds R[2] = 7,
// R[1] = 8, R[0] = 9. An index out of bounds reads 0 for int (7.4.6).
module top_c10;
  class A #(int VALS[3] = '{1, 2, 3}, int R[2:0] = '{7, 8, 9});
    function int at(int i);
      return VALS[i];
    endfunction
    function int sum();
      int s = 0;
      foreach (VALS[i]) s += VALS[i] * (i + 1);
      return s;
    endfunction
    function int r_at(int i);
      return R[i];
    endfunction
  endclass

  int failures;

  initial begin
    static A #('{4, 5, 6}) a = new;
    static A d = new;
    if (a.at(0) != 4 || a.at(1) != 5 || a.at(2) != 6 || a.at(3) != 0)
      failures++;
    if (a.sum() != 32 || d.sum() != 14)
      failures++;
    if (d.at(1) != 2 || d.r_at(2) != 7 || d.r_at(0) != 9) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_base_localparam_width ====
// IEEE 1800-2023 8.13, 8.15, 8.25: a derived class names a parameter or
// local parameter of its base class, a public element it inherits, as a
// constant: in a width inside a method and as a value. The base C #(M + 1)
// of D #(4) has N = 5 and W = 10; the base C #(3) of E has W = 6; the
// unparameterized base B gives W0 = 6 and W1 = 7.
module top_c11;
  class C #(int N = 4);
    localparam int W = N * 2;
  endclass

  class D #(int M = 2) extends C #(M + 1);
    function int width();
      logic [W-1:0] v;
      v = '1;
      return $bits(v);
    endfunction
    function int value();
      return W + N;
    endfunction
  endclass

  class E extends C #(3);
    function int width();
      logic [W-1:0] v;
      return $bits(v);
    endfunction
  endclass

  class B;
    localparam int W0 = 6;
    localparam int W1 = W0 + 1;
  endclass

  class F extends B;
    function int width();
      logic [W1-1:0] v;
      v = '1;
      return $bits(v) + 100 * (v == 7'h7f) + 1000 * W0;
    endfunction
  endclass

  int failures;

  initial begin
    static D #(4) d = new;
    static D dd = new;
    static E e = new;
    static F f = new;
    if (d.width() != 10 || d.value() != 15) failures++;
    if (dd.width() != 6 || dd.value() != 9) failures++;
    if (e.width() != 6) failures++;
    if (f.width() != 6107) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_base_string_parameter_forwarding ====
// IEEE 1800-2023 8.25, 6.20.2: a derived class forwards its own string
// value parameter to its base's string parameter in the extends clause, and
// binds the base's real parameter: D #("dd") has the base S #("dd", 0.25),
// the default D has S #("pp", 0.25).
module top_c12;
  class S #(string NAME = "dflt", real SCALE = 1.5);
    function string name();
      return NAME;
    endfunction
    function real scaled(int x);
      return x * SCALE;
    endfunction
  endclass

  class D #(string P = "pp") extends S #(P, 0.25);
  endclass

  int failures;

  initial begin
    static D #("dd") d = new;
    static D e = new;
    if (d.name() != "dd" || e.name() != "pp") failures++;
    if (d.scaled(4) != 1.0 || e.scaled(8) != 2.0) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_base_type_parameter_name ====
// IEEE 1800-2023 8.13, 8.25: a derived class names the type parameter of
// its parameterized base, which the extends clause binds to the derived
// class's own type parameter: inside D #(byte) the base's T is byte, inside
// D #(shortint) it is shortint, and a second level of derivation keeps it.
module top_c13;
  class B #(type T = int);
    T held;
  endclass

  class D #(type U = int) extends B #(U);
    function int width();
      T probe;
      return $bits(probe);
    endfunction
    function T pass(T value);
      held = value;
      return held;
    endfunction
  endclass

  class E extends D #(logic [11:0]);
    function int width_e();
      T probe;
      return $bits(probe);
    endfunction
  endclass

  int failures;

  initial begin
    static D #(byte) a = new;
    static D #(shortint) b = new;
    static D c = new;
    static E e = new;
    if (a.width() != 8 || b.width() != 16 || c.width() != 32) failures++;
    if (e.width() != 12 || e.width_e() != 12) failures++;
    if (a.pass(8'sh7f) != 127 || b.pass(-2) != -2) failures++;
    if (e.pass(12'hfff) != 12'hfff) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_instance_constraint_parameters ====
// IEEE 1800-2023 6.22, 8.25, 18.5: the classes of each module instance read
// that instance's parameters, so their constraints use the instance's values,
// including a localparam computed from them and an inherited constraint.
module m #(int W = 4, int N = 2);
  localparam int L = W * 2;
  class Base;
    rand int x;
    constraint base_c { x >= 0; x < W; }
  endclass
  class Item extends Base;
    rand int y;
    rand int z;
    rand int a[];
    constraint item_c {
      y inside {[0 : L - 1]};
      z dist { W := 1, L := 1 };
      a.size() == N;
    }
  endclass
  int bad;
  int max_x;
  int max_y;
  initial begin
    static Item item = new;
    for (int i = 0; i < 200; i++) begin
      if (item.randomize() != 1) bad++;
      else if (item.x >= W || item.y >= L || (item.z != W && item.z != L)
               || item.a.size() != N)
        bad++;
      if (item.x > max_x) max_x = item.x;
      if (item.y > max_y) max_y = item.y;
    end
  end
endmodule
module top_c14;
  m #(.W(3), .N(5)) a ();
  m #(.W(100)) b ();
  for (genvar g = 0; g < 2; g++) begin : gen
    m #(.W(10 + g)) c ();
  end
  initial begin
    #1;
    if (a.bad == 0 && b.bad == 0 && gen[0].c.bad == 0 && gen[1].c.bad == 0
        && a.max_x == 2 && a.max_y == 5 && b.max_x >= 50 && b.max_y >= 100
        && gen[0].c.max_x == 9 && gen[1].c.max_x == 10)
      $display("PASS");
    else
      $display("FAIL a=%0d/%0d/%0d b=%0d/%0d/%0d g=%0d/%0d", a.bad, a.max_x,
               a.max_y, b.bad, b.max_x, b.max_y, gen[0].c.max_x,
               gen[1].c.max_x);
  end
endmodule


// ==== sv_class_instance_runtime_services ====
// IEEE 1800-2023 6.22, 8.26, 18.5: each instance of a module has classes of
// its own; their objects still dispatch through implemented interface
// classes and randomize under their class's constraints.
module m_c15 #(int LIMIT = 4);
  interface class Courier;
    pure virtual function int deliver();
  endclass
  class Car implements Courier;
    virtual function int deliver();
      return LIMIT;
    endfunction
  endclass
  class Item;
    rand bit [3:0] mode;
    rand bit [7:0] data[3];
    constraint mode_c { mode inside {[1 : 3]}; }
    constraint data_c {
      foreach (data[i]) {
        solve mode before data[i];
        data[i] == mode;
      }
    }
  endclass
  function automatic int send(Courier courier);
    return courier.deliver();
  endfunction
  int sent;
  int ok;
  initial begin
    static Car car = new;
    static Item item = new;
    sent = send(car);
    ok = item.randomize() with { mode <= 2; };
    if (ok == 1 && item.mode inside {[1 : 2]} && item.data[2] == item.mode)
      ok = 2;
  end
endmodule
module top_c16;
  m_c15 #(.LIMIT(5)) a ();
  m_c15 #(.LIMIT(7)) b ();
  initial begin
    #1;
    if (a.sent == 5 && b.sent == 7 && a.ok == 2 && b.ok == 2)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d", a.sent, b.sent, a.ok, b.ok);
  end
endmodule
