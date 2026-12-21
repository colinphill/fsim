// fsim: top=sv_kernel_associative_sparse top=sv_kernel_container_methods top=sv_kernel_count_bits top=sv_kernel_queue_dynamic_array top=sv_kernel_random top=sv_kernel_real_math top=sv_kernel_string_containers top=sv_kernel_string_ops top=sv_kernel_string_variables top=top top=sv_module_items top=multiclock_sequence_top top=b58_mutable_index_callable_fold top=sv_nested_element_patterns top=sv_net_data_types top=b58_nonansi_empty_selected_ports_20261013 top=sv_operand_signedness top=sv_package_class_handles top=sv_package_handle_initializers top=b58_package_module_variable_identity std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_kernel_associative_sparse ====
// IEEE 1800-2023 7.8, 7.9, 7.4.6: automatic associative arrays with integral
// indices and fixed arrays too large to hold densely, held by the compiled
// kernel. Associative reads of missing keys, a `default:` value, exists,
// delete, num, first/last/next/prev in signed and unsigned index order,
// whole copies; sparse array reads of unknown and out-of-range indices,
// writes back to the background, a copy, enough writes to fill the array
// densely, and contents kept across a suspension.
module sv_kernel_associative_sparse;
  int failures;

  task automatic check(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  function automatic void associative();
    int a[int];
    int c[int];
    byte s[byte];
    bit [3:0] u[bit [3:0]];
    int d[int];
    int k;
    int sum;
    byte sk;
    bit [3:0] uk;

    a[5] = 50;
    a[-3] = 30;
    a[100] = 1000;
    a[0] = 7;
    check("num", a.num(), 4);
    check("read", a[-3], 30);
    check("missing key", a[42], 0);
    check("exists", a.exists(5), 1);
    check("not exists", a.exists(6), 0);
    check("first", a.first(k), 1);
    check("first key", k, -3);
    sum = 0;
    do sum += a[k]; while (a.next(k));
    check("walk", sum, 1087);
    check("last", a.last(k), 1);
    check("last key", k, 100);
    check("prev", a.prev(k), 1);
    check("prev key", k, 5);
    k = 1000;
    check("next past the end", a.next(k), 0);
    check("key kept", k, 1000);
    a.delete(0);
    a.delete(77);
    check("deleted key", a.exists(0), 0);
    c = a;
    a.delete();
    check("emptied", a.num(), 0);
    check("copy num", c.num(), 3);
    check("copy read", c[100], 1000);
    check("empty first", a.first(k), 0);

    s[-128] = 1;
    s[127] = 2;
    s[-1] = 3;
    check("signed first", s.first(sk), 1);
    check("signed first key", sk, -128);
    check("signed last", s.last(sk), 1);
    check("signed last key", sk, 127);

    u[4'hf] = 4'd1;
    u[4'h1] = 4'd2;
    check("unsigned first", u.first(uk), 1);
    check("unsigned first key", uk, 1);
    check("unsigned next", u.next(uk), 1);
    check("unsigned next key", uk, 15);

    d = '{1: 10, 2: 20, default: -1};
    check("default read", d[9], -1);
    check("default num", d.num(), 2);
    c = d;
    c.delete();
    check("copy keeps default", c[9], -1);

    for (int i = 0; i < 300; i++) a[i * 7 % 101] = i;
    sum = 0;
    if (a.first(k)) do sum += a[k]; while (a.next(k));
    check("many num", a.num(), 101);
    check("many sum", sum, 25149);
  endfunction

  function automatic void sparse();
    logic [7:0] m[16777215:0];
    logic [7:0] c[16777215:0];
    bit w[0:16777215];
    integer index;
    int ones;

    m[5] = 8'h55;
    m[16777215] = 8'h1x;
    if (m[7] !== 8'bxxxx_xxxx) begin
      $display("FAIL unwritten element: %b", m[7]);
      failures++;
    end
    index = 'x;
    if (m[index] !== 8'bxxxx_xxxx) begin
      $display("FAIL unknown index read: %b", m[index]);
      failures++;
    end
    index = 16777216;
    if (m[index] !== 8'bxxxx_xxxx) begin
      $display("FAIL out-of-range read: %b", m[index]);
      failures++;
    end
    check("read back", m[5], 8'h55);
    m[5] = 8'hxx;
    if (m[5] !== 8'bxxxx_xxxx) begin
      $display("FAIL background write: %b", m[5]);
      failures++;
    end
    m[0] = 8'h11;
    c = m;
    m[0] = 8'h77;
    check("copy element", c[0], 8'h11);
    check("source element", m[0], 8'h77);
    if (c[16777215] !== 8'b0001_xxxx) begin
      $display("FAIL copied four-state element: %b", c[16777215]);
      failures++;
    end

    for (int i = 0; i < 100000; i++) w[i * 13 % 16777216] = 1'b1;
    ones = 0;
    for (int i = 0; i < 200000; i++) ones += w[i];
    check("dense ones", ones, 15385);
    w[13] = 1'b0;
    check("dense clear", w[13], 0);
    check("dense untouched", w[14], 0);
  endfunction

  task automatic kept(output int first, output int count, output int bit_sum);
    int a[int];
    bit w[0:16777215];
    a[-7] = 70;
    a[9] = 90;
    w[100] = 1'b1;
    #10;
    a[3] = 30;
    w[200] = 1'b1;
    void'(a.first(first));
    count = a.num();
    bit_sum = w[100] + w[200] + w[300];
  endtask

  initial begin
    int first;
    int count;
    int bit_sum;
    associative();
    sparse();
    kept(first, count, bit_sum);
    check("kept first", first, -7);
    check("kept count", count, 3);
    check("kept sparse", bit_sum, 2);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_container_methods ====
// IEEE 1800-2023 7.12, 11.4.5, 11.4.11: whole-array operations on queues,
// dynamic arrays and associative arrays in automatic tasks, held by the
// compiled kernel. Equality and case equality of whole arrays (sizes, keys,
// unknown bits, real and string elements), the conditional operator with a
// known and an unknown condition, the reduction methods with and without a
// `with` clause, the ordering methods (stable keyed sorts, signed and
// four-state elements), the locator methods (bounded results, the result
// being the source itself), streaming to and from arrays (11.4.14: slices,
// four-state and string elements, a two-state target, several targets),
// and arrays kept across a suspension.
module sv_kernel_container_methods;
  int failures;

  task automatic check(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic check_bits(input string what, input logic [7:0] got, input logic [7:0] want);
    if (got !== want) begin
      $display("FAIL %s: got %b want %b", what, got, want);
      failures++;
    end
  endtask

  task automatic check_queue(input string what, input int got[$], input int want[$]);
    if (got != want) begin
      $display("FAIL %s: size %0d want %0d", what, got.size(), want.size());
      failures++;
    end
  endtask

  task automatic equality();
    int q[$], r[$];
    logic [7:0] l[$], m[$];
    real f[$], g[$];
    string s[$], u[$];
    int a[int], b[int];
    int sa[string], sb[string];
    logic e;
    q = {1, 2, 3, 4};
    r = {1, 2, 3, 4};
    check("equal", q == r, 1);
    check("not equal", q != r, 0);
    r[2] = 9;
    check("element differs", q == r, 0);
    check("case element differs", q === r, 0);
    r = q;
    r.push_back(5);
    check("size differs", q == r, 0);
    l = {8'h1x, 8'h22};
    m = {8'h1x, 8'h22};
    e = l == m;
    check_bits("unknown bits", {7'b0, e}, 8'b0000000x);
    check("case equal unknown bits", l === m, 1);
    m[1] = 8'h23;
    check("known difference decides", l == m, 0);
    f = {0.0, 1.5};
    g = {-0.0, 1.5};
    check("real elements", f == g, 1);
    s = {"a", "bc"};
    u = {"a", "bc"};
    check("strings", s == u, 1);
    u[1] = "bd";
    check("strings differ", s == u, 0);
    a[1] = 1;
    a[5] = 2;
    b[1] = 1;
    b[5] = 2;
    check("associative", a == b, 1);
    b.delete(5);
    b[6] = 2;
    check("keys differ", a == b, 0);
    sa["k"] = 1;
    sb["k"] = 1;
    check("string keys", sa == sb, 1);
    sb["j"] = 1;
    check("string keys differ", sa == sb, 0);
  endtask

  task automatic conditional();
    int q[$], r[$], e[$];
    logic [7:0] l[$], m[$];
    string s[$], u[$];
    logic c;
    q = {1, 2, 3, 4};
    r = {1, 7, 3, 4, 5};
    c = 1;
    e = c ? q : r;
    check_queue("true", e, '{1, 2, 3, 4});
    c = 0;
    e = c ? q : r;
    check_queue("false", e, '{1, 7, 3, 4, 5});
    c = 'x;
    e = c ? q : r;
    check("unknown, sizes differ", e.size(), 0);
    r = {1, 7, 3, 4};
    e = c ? q : r;
    check_queue("unknown, elementwise", e, '{1, 0, 3, 4});
    e = c ? q : q;
    check_queue("unknown, equal", e, '{1, 2, 3, 4});
    l = {8'h1x, 8'h22};
    m = {8'h1x, 8'h23};
    m = c ? l : m;
    check_bits("equal elements kept", m[0], 8'h1x);
    check_bits("differing bits", m[1], 8'hxx);
    s = {"a", "b"};
    u = {"a", "x"};
    s = c ? s : u;
    check("string kept", s[0] == "a", 1);
    check("string differs", s[1] == "", 1);
  endtask

  task automatic reductions();
    int q[$], e[$];
    logic [7:0] l[$];
    int a[int];
    q = {1, 2, 3, 4, 5};
    check("sum", q.sum(), 15);
    check("product", q.product(), 120);
    check("and", q.and(), 0);
    check("or", q.or(), 7);
    check("xor", q.xor(), 1);
    check("sum with", q.sum() with (item > 2 ? item : 0), 12);
    check("sum of indices", q.sum() with (item.index), 10);
    check("empty sum", e.sum(), 0);
    check("empty product", e.product(), 1);
    check("empty and", e.and(), -1);
    l = {8'h01, 8'h0x};
    check_bits("unknown sum", l.sum(), 8'hxx);
    a[3] = 4;
    a[9] = 6;
    check("associative sum", a.sum(), 10);
  endtask

  task automatic ordering();
    int q[$], r[$];
    int d[];
    int unsigned u[$];
    logic signed [7:0] l[$];
    q = {5, -3, 9, 1, 9, 0, -3, 7};
    r = q;
    r.sort();
    check_queue("sort", r, '{-3, -3, 0, 1, 5, 7, 9, 9});
    r = q;
    r.rsort();
    check_queue("rsort", r, '{9, 9, 7, 5, 1, 0, -3, -3});
    r = q;
    r.reverse();
    check_queue("reverse", r, '{7, -3, 0, 9, 1, 9, -3, 5});
    r = q;
    r.sort() with (item > 4 ? item : 0);
    check_queue("stable keyed sort", r, '{-3, 1, 0, -3, 5, 7, 9, 9});
    r = q;
    r.rsort() with (item < 0 ? -item : item);
    check_queue("keyed rsort", r, '{9, 9, 7, 5, -3, -3, 1, 0});
    u = {32'hffff_ffff, 1, 0, 7};
    u.sort();
    check("unsigned sort", u[3], 32'hffff_ffff);
    l = {8'sh7f, 8'sh80, 8'b0000_x000, 8'b1zzz_0000, 8'sh00, -8'sd1};
    l.sort();
    check_bits("signed sort 0", l[0], 8'h80);
    check_bits("signed sort 1", l[1], 8'hff);
    check_bits("signed sort 2", l[2], 8'b1zzz_0000);
    check_bits("signed sort 3", l[3], 8'h00);
    check_bits("signed sort 4", l[4], 8'b0000_x000);
    check_bits("signed sort 5", l[5], 8'h7f);
    d = new[5];
    foreach (d[i]) d[i] = 10 - i * 3;
    d.sort();
    check("dynamic sort", d[0], -2);
    check("dynamic sort last", d[4], 10);
  endtask

  task automatic locators();
    int q[$], r[$];
    int b[$:2];
    logic signed [7:0] l[$];
    q = {5, -3, 9, 1, 9, 0, -3, 7};
    r = q.min();
    check_queue("min", r, '{-3});
    r = q.max();
    check_queue("max", r, '{9});
    r = q.unique();
    check_queue("unique", r, '{5, -3, 9, 1, 0, 7});
    r = q.unique_index();
    check_queue("unique_index", r, '{0, 1, 2, 3, 5, 7});
    r = q.find(x) with (x > 4);
    check_queue("find", r, '{5, 9, 9, 7});
    r = q.find_index(x) with (x == 9);
    check_queue("find_index", r, '{2, 4});
    r = q.find_first_index(x) with (x < 0);
    check_queue("find_first_index", r, '{1});
    r = q.find_last_index(x) with (x < 0);
    check_queue("find_last_index", r, '{6});
    r = q.find_first(x) with (x > 100);
    check("nothing found", r.size(), 0);
    r = q.min() with (item < 0 ? 0 : item);
    check_queue("keyed min", r, '{-3});
    r = q.unique() with (item > 4 ? 1 : 0);
    check_queue("keyed unique", r, '{5, -3});
    r = q.find with (item.index > 5);
    check_queue("by index", r, '{-3, 7});
    q = q.find(x) with (x != 9);
    check_queue("into the source", q, '{5, -3, 1, 0, -3, 7});
    b = q.find(x) with (x != 100);
    check("bounded result", b.size(), 3);
    r.delete();
    r = r.max();
    check("empty max", r.size(), 0);
    l = {8'sh01, 8'b0000_00x1, 8'sh01};
    l = l.unique();
    check("unknown elements are distinct", l.size(), 2);
    #10;
    check_queue("kept after a wait", q, '{5, -3, 1, 0, -3, 7});
    q.sort();
    check_queue("sorted after a wait", q, '{-3, -3, 0, 1, 5, 7});
  endtask

  task automatic streams();
    byte q[$];
    bit [3:0] n[$];
    logic [7:0] l[$];
    string s[$];
    bit [31:0] v;
    logic [15:0] w;
    byte a, b;
    q = {8'h12, 8'h34, 8'hAB};
    v = {>>{q}};
    check("pack", v, 32'h1234ab00);
    v = {<<{q}};
    check("bit reverse", v, 32'hd52c4800);
    v = {<<8{q}};
    check("byte slices", v, 32'hab341200);
    v = {<<4{q}};
    check("nibble slices", v, 32'hba432100);
    n = {>>{16'hBEEF}};
    check("unpack resizes", n.size(), 4);
    check("unpack first", n[0], 4'hb);
    check("unpack last", n[3], 4'hf);
    l = {8'b1010_x0z1, 8'h0f};
    w = {>>{l}};
    if (w !== 16'b1010_x0z1_0000_1111) begin
      $display("FAIL four-state stream: %b", w);
      failures++;
    end
    q = {>>byte{l}};
    check("two-state target", unsigned'(q[0]), 8'b1010_0001);
    {>>{a, b, n}} = 32'hDEAD_BEEF;
    check("first target", unsigned'(a), 8'hde);
    check("second target", unsigned'(b), 8'had);
    s = {"AB", "c"};
    v = {>>{s}};
    check("strings", v, 32'h41426300);
    v = {>>{q, 8'h55}};
    check("array and value", v, 32'ha10f5500);
    #10;
    q = {8'h01};
    v = {<<{q}};
    check("after a wait", v, 32'h80000000);
  endtask

  initial begin
    equality();
    conditional();
    reductions();
    ordering();
    locators();
    streams();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_count_bits ====
// IEEE 1800-2023 20.9: $countones and $countbits compiled into the kernel,
// on narrow, 64-bit, wide and very wide (word-loop) values, with every
// control-bit combination (0, 1, X, Z, repeated controls), in a
// combinational always block and in an initial block across a suspension.
module sv_kernel_count_bits;
  int failures;
  logic [7:0] n;
  logic [63:0] m;
  logic [99:0] w;
  logic [1023:0] v;
  bit [3:0] b;
  int comb;

  task automatic check(input string what, input int got, input int want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  always @(n) comb = $countones(n) + $countbits(n, 1'bx, 1'bz);

  initial begin
    n = 8'b1x0z_1101;
    #1;
    check("comb", comb, 6);
    check("ones", $countones(n), 4);
    check("zeros", $countbits(n, 0), 2);
    check("x", $countbits(n, 'x), 1);
    check("z", $countbits(n, 'z), 1);
    check("all", $countbits(n, 0, 1, 'x, 'z), 8);
    check("repeated", $countbits(n, 1, 1), 4);
    m = {32'hffff_ffff, 28'h0, 4'bxzx1};
    check("64 ones", $countones(m), 33);
    check("64 x", $countbits(m, 'x), 2);
    check("64 zeros and z", $countbits(m, 0, 'z), 29);
    w = {4'bxzzz, 96'h0};
    w[0] = 1;
    w[64] = 1;
    w[65] = 1'bx;
    check("wide ones", $countones(w), 2);
    check("wide x", $countbits(w, 'x), 2);
    check("wide z", $countbits(w, 'z), 3);
    check("wide zeros", $countbits(w, 0), 93);
    v = '1;
    v[700] = 1'bz;
    v[3] = 1'bx;
    v[1023] = 0;
    check("very wide ones", $countones(v), 1021);
    check("very wide unknown", $countbits(v, 'x, 'z), 2);
    check("very wide zeros", $countbits(v, 0), 1);
    b = 4'b1011;
    check("two-state", $countones(b), 3);
    check("two-state zeros", $countbits(b, 0), 1);
    check("two-state x", $countbits(b, 'x), 0);
    #1;
    check("after a wait", $countones(w ^ 100'h3), 2);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_queue_dynamic_array ====
// IEEE 1800-2023 7.5, 7.10: automatic queues and dynamic arrays of packed
// elements, held by the compiled kernel. new[] with and without an
// initializer, element reads and writes (out of range reads give the
// default, a write one past the end of a queue appends), size, delete,
// push, pop (an empty queue pops the default), insert, bounded queues,
// whole copies, and queue contents kept across a suspension.
module sv_kernel_queue_dynamic_array;
  logic clk = 1'b0;
  int failures;

  always #5 clk = ~clk;

  task automatic check(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  function automatic void values();
    int d[];
    int c[];
    int q[$];
    logic [7:0] lq[$];
    bit [3:0] bq[$:2];
    int index;
    int sum;
    logic [7:0] popped;

    d = new[2];
    d[0] = 5;
    d[1] = 7;
    index = 5;
    check("dynamic read past the end", d[index], 0);
    check("dynamic size", d.size(), 2);
    d = new[4](d);
    check("resized keeps 0", d[0], 5);
    check("resized keeps 1", d[1], 7);
    check("resized fills", d[3], 0);
    c = d;
    d.delete();
    check("deleted size", d.size(), 0);
    check("copy size", c.size(), 4);
    check("copy element", c[1], 7);
    d = new[3](c);
    check("shrunk copy", d[2], 0);
    d = new[2](d);
    check("own initializer", d[1], 7);

    q.push_back(3);
    q.push_front(1);
    q.insert(1, 2);
    check("queue 0", q[0], 1);
    check("queue 1", q[1], 2);
    check("queue 2", q[2], 3);
    check("pop front", q.pop_front(), 1);
    check("pop back", q.pop_back(), 3);
    check("popped size", q.size(), 1);
    q[1] = 9;
    q[5] = 4;
    check("append at size", q[1], 9);
    check("write past the end", q.size(), 2);
    q.delete(0);
    check("delete index", q[0], 9);
    q.insert(7, 1);
    check("insert past the end", q.size(), 1);
    for (int k = 0; k < 100; k++) q.push_front(k);
    sum = 0;
    for (int k = 0; k < q.size(); k++) sum += q[k];
    check("wrapped size", q.size(), 101);
    check("wrapped sum", sum, 4959);
    check("wrapped last", q[q.size() - 1], 9);

    lq.push_back(8'b0001_xxxx);
    if (lq[0] !== 8'b0001_xxxx) begin
      $display("FAIL four-state element: %b", lq[0]);
      failures++;
    end
    if (lq[9] !== 8'bxxxx_xxxx) begin
      $display("FAIL four-state read past the end: %b", lq[9]);
      failures++;
    end
    void'(lq.pop_back());
    popped = lq.pop_back();
    if (popped !== 8'bxxxx_xxxx) begin
      $display("FAIL empty four-state pop: %b", popped);
      failures++;
    end

    for (int k = 0; k < 5; k++) bq.push_back(4'(k));
    check("bounded size", bq.size(), 3);
    check("bounded last", bq[2], 2);
    bq.push_front(4'd9);
    check("bounded front", bq[0], 9);
    check("bounded keeps the first", bq[2], 1);
    check("bounded size after push_front", bq.size(), 3);
  endfunction

  task automatic window(input int count, output int first, output int last,
      output int size);
    int q[$];
    for (int k = 0; k < count; k++) begin
      @(posedge clk);
      q.push_back(k * 3);
      if (q.size() > 3) void'(q.pop_front());
    end
    first = q[0];
    last = q[q.size() - 1];
    size = q.size();
  endtask

  initial begin
    int first;
    int last;
    int size;
    values();
    window(6, first, last, size);
    check("window first", first, 9);
    check("window last", last, 15);
    check("window size", size, 3);
    window(2, first, last, size);
    check("short window first", first, 0);
    check("short window size", size, 2);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_random ====
// IEEE 1800-2023 18.13, 18.14, 20.15, 7.12.2: random draws compiled into
// the kernel. $urandom_range stays within its bounds (either order, a
// one-value range, the full 32-bit range), an unknown bound gives X, $random
// is an int, shuffle() permutes the elements, fork children draw from their
// own streams (one child's draws do not move a sibling's), and draws in a
// clocked always block and after a suspension keep working.
module sv_kernel_random;
  int failures;
  bit clk;
  int sampled[$];

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      $display("FAIL %s", what);
      failures++;
    end
  endtask

  always @(posedge clk) sampled.push_back($urandom_range(7, 3));

  task automatic ranges();
    int value;
    logic [7:0] unknown;
    bit [3:0] narrow;
    for (int i = 0; i < 200; i++) begin
      value = $urandom_range(10);
      check("range 0..10", value >= 0 && value <= 10);
      value = $urandom_range(5, 9);
      check("range 5..9", value >= 5 && value <= 9);
      value = $urandom_range(9, 5);
      check("swapped bounds", value >= 5 && value <= 9);
    end
    check("one value", $urandom_range(3, 3) == 3);
    narrow = 4'd12;
    value = $urandom_range(narrow, 100);
    check("narrow bound", value >= 12 && value <= 100);
    unknown = 8'bx;
    check("unknown bound", $urandom_range(unknown) == 0);
    value = $urandom_range(32'hffff_ffff, 0);
    value = $random;
    value = $urandom;
    #1;
    value = $urandom_range(2);
    check("after a wait", value >= 0 && value <= 2);
  endtask

  task automatic shuffles();
    int q[$];
    int seen;
    int moved;
    for (int round = 0; round < 20; round++) begin
      q = {1, 2, 3, 4, 5, 6, 7, 8};
      q.shuffle();
      seen = 0;
      foreach (q[i]) seen |= 1 << q[i];
      check("permutation", seen == 'h1fe && q.size() == 8);
      foreach (q[i]) if (q[i] != i + 1) moved++;
    end
    check("elements move", moved != 0);
    q = {5};
    q.shuffle();
    check("one element", q[0] == 5);
    q.delete();
    q.shuffle();
    check("empty", q.size() == 0);
  endtask

  task automatic children();
    int first[4];
    int second[4];
    fork
      for (int i = 0; i < 4; i++) first[i] = $urandom;
      for (int i = 0; i < 4; i++) second[i] = $urandom;
    join
    check("children draw their own streams", first != second);
  endtask

  initial begin
    ranges();
    shuffles();
    children();
    repeat (6) begin
      #1 clk = 1;
      #1 clk = 0;
    end
    check("always draws", sampled.size() == 6);
    foreach (sampled[i]) check("always range", sampled[i] >= 3 && sampled[i] <= 7);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_real_math ====
// IEEE 1800-2023 6.12, 11.3.1, 20.5, 20.8: real, shortreal, realtime and
// time arithmetic, comparisons and conversions, and the math and
// conversion functions, compiled into the kernel: rounding to nearest away
// from zero on conversion to an integer, truncation by $rtoi, wrap of a
// huge real to 64 bits, infinities and NaN from division and $sqrt/$ln,
// unknown bits of an integer read as zero by $itor, shortreal rounding,
// time comparisons with reals, in a combinational always block and
// across a suspension. A value written to an element of a dynamic,
// queue, associative, fixed or nested array, to a structure member or a
// mailbox, or passed to $realtobits converts to its type: shortreal, time
// and integral values to real, real to integral (6.12.1, 6.12.2, 15.4);
// a conditional with a shortreal and an integral alternative is shortreal
// (11.4.11).
module sv_kernel_real_math;
  int failures;
  real a, b, c;
  shortreal s, u;
  time tm;
  realtime rt;
  int i;
  longint li;
  bit [63:0] bits;
  logic [7:0] lx;

  task automatic check(input string what, input bit ok);
    if (!ok) begin
      $display("FAIL %s", what);
      failures++;
    end
  endtask

  function automatic bit near(input real got, input real want);
    return got - want < 1e-9 && want - got < 1e-9;
  endfunction

  always @(a) c = a * 1.5 + b / 4.0;

  initial begin
    a = 2.25;
    b = -7.0;
    #1;
    check("always block", near(c, 1.625));
    check("add", a + b == -4.75);
    check("subtract", a - b == 9.25);
    check("multiply", a * b == -15.75);
    check("divide", near(a / b, -0.32142857142857145));
    check("divide by zero", a / 0.0 > 1e308);
    check("negative infinity", -a / 0.0 < -1e308);
    check("compare", !(a == b) && a != b && !(a < b) && !(a <= b) && a > b && a >= b);
    s = 1.1;
    u = 2.2;
    check("shortreal add", $shortrealtobits(s + u) == 32'h40533334);
    check("shortreal compare", s < u);
    i = a;
    check("to int", i == 2);
    i = -2.5;
    check("round away from zero, negative", i == -3);
    i = 2.5;
    check("round away from zero", i == 3);
    li = b * 1e12;
    check("to longint", li == -64'sd7000000000000);
    tm = a * 3;
    check("to time", tm == 7);
    tm = 10;
    rt = tm * 0.5;
    check("time times real", rt == 5.0);
    check("time compare", tm > 3 && tm + 5 == 15);
    check("rtoi", $rtoi(-3.99) == -3 && $rtoi(1e3) == 1000);
    check("itor", $itor(-5) == -5.0);
    bits = $realtobits(a);
    check("realtobits", bits == 64'h4002000000000000);
    check("bitstoreal", $bitstoreal(bits) == 2.25);
    check("shortrealtobits", $shortrealtobits(s) == 32'h3f8ccccd);
    check("bitstoshortreal", $bitstoshortreal(32'h3f800000) == 1.0);
    check("ln", near($ln(a), 0.8109302162163288));
    check("log10", near($log10(100.0), 2.0));
    check("exp", near($exp(1.0), 2.718281828459045));
    check("sqrt", $sqrt(a) == 1.5);
    check("pow", near($pow(2.0, 10.0), 1024.0));
    check("floor and ceil", $floor(-a) == -3.0 && $ceil(a) == 3.0);
    check("trig", near($sin(0.0), 0.0) && near($cos(0.0), 1.0) && near($atan2(1.0, 1.0), 0.7853981633974483));
    check("hypot", $hypot(3.0, 4.0) == 5.0);
    check("hyperbolic", near($tanh(0.0), 0.0) && near($asinh(0.0), 0.0) && near($cosh(0.0), 1.0));
    check("nan", $sqrt(-1.0) != $sqrt(-1.0));
    check("ln of zero", $ln(0.0) < -1e308);
    lx = 8'b1x01_0011;
    check("unknown bits read as zero", $itor(lx) == 147.0);
    li = 64'h7fff_ffff_ffff_ffff;
    check("int to real rounding", $itor(li) == 9223372036854775808.0);
    a = 1e30;
    li = a;
    check("wrap to 64 bits", li == 64'sd5076964154930102272);
    check("integer plus real", 7 + a == 1e30);
    begin : element_conversions
      shortreal h;
      real rd[], rq[$], raa[int], rfix[2], rn[$][$], got;
      int id[], k, big;
      bit sel;
      struct { real r; int n; } rs;
      mailbox #(real) rmb;
      h = 1.5;
      k = 3;
      big = 16777217;
      sel = 1;
      rd = new[2];
      rd[0] = h;
      check("shortreal to a dynamic array element", rd[0] == 1.5);
      rd[1] = tm;
      check("time to a dynamic array element", rd[1] == 10.0);
      rq.push_back(0.0);
      rq[0] = sel ? h : k;
      check("shortreal conditional to a queue element", rq[0] == 1.5);
      raa[3] = h;
      check("shortreal to an associative element", raa[3] == 1.5);
      rfix[1] = !sel ? h : big;
      check("shortreal-or-integral conditional is shortreal", rfix[1] == 16777216.0);
      rn = '{'{0.0}};
      rn[0][0] = h;
      check("shortreal to a nested queue element", rn[0][0] == 1.5);
      rs.r = h;
      check("shortreal to a structure member", rs.r == 1.5);
      rmb = new;
      void'(rmb.try_put(h));
      void'(rmb.try_get(got));
      check("shortreal through a real mailbox", got == 1.5);
      check("shortreal conditional to realtobits", $realtobits(sel ? h : k) == 64'h3ff8000000000000);
      id = new[2];
      id[0] = -2.5;
      check("real to an int element", id[0] == -3);
      id[1] = h;
      check("shortreal to an int element", id[1] == 2);
      check("shortreal argument of realtobits", $realtobits(h) == 64'h3ff8000000000000);
      check("real argument of shortrealtobits", $shortrealtobits(rd[1]) == 32'h41200000);
      begin : typeless_and_time
        mailbox anything;
        struct { time t; int n; } stamp;
        real out;
        anything = new;
        void'(anything.try_put(2.25));
        void'(anything.try_get(out));
        check("real through a typeless mailbox", out == 2.25);
        stamp.t = 2.6;
        check("real to a time member", stamp.t == 3);
      end
    end
    #1;
    check("after a wait", a * b == -7e30);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_string_containers ====
// IEEE 1800-2023 7.4.6, 7.5, 7.9, 7.10: queues, dynamic arrays and
// associative arrays of strings in automatic tasks, held by the compiled
// kernel. Element reads and writes (invalid, out-of-range and missing
// indices read the empty string or the `default:` text; a queue write one
// past the end appends), push/pop at both ends, delete of one element and
// of all, queue concatenation (including the queue itself), a bounded
// queue, new[n] with and without an initializer, whole copies, associative
// traversal, integral and string keys (std::string order, the empty key,
// bytes above 0x7f), and elements kept across a suspension.
module sv_kernel_string_containers;
  int failures;

  task automatic check(input string what, input string got, input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\" want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  task automatic check_int(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic queues();
    string q[$];
    string b[$:2];
    string d[];
    string e[];
    int p[$];
    string s;
    integer unknown;
    unknown = 'x;
    q.push_back("one");
    q.push_front("zero");
    q.push_back("two");
    s = q[1];
    check("read", s, "one");
    q[0] = "ZERO";
    q[3] = "three";
    q[9] = "nine";
    q[-1] = "negative";
    q[unknown] = "unknown";
    check_int("size", q.size(), 4);
    check("written", q[0], "ZERO");
    check("appended", q[3], "three");
    check("out of range", q[9], "");
    check("unknown index", q[unknown], "");
    s = q.pop_back();
    check("pop_back", s, "three");
    s = q.pop_front();
    check("pop_front", s, "ZERO");
    q.delete(1);
    check_int("deleted one", q.size(), 1);
    check("after delete", q[0], "one");
    for (int i = 0; i < 40; i++) q.push_back($sformatf("item%0d", i));
    check_int("grown", q.size(), 41);
    check("grown element", q[40], "item39");
    q = {q[0], "mid", q[1]};
    check_int("concatenation", q.size(), 3);
    check("concatenated", q[1], "mid");
    q = {q, q};
    check_int("self concatenation", q.size(), 6);
    check("self concatenated", q[4], "mid");
    b.push_back("a");
    b.push_back("b");
    b.push_back("c");
    b.push_back("d");
    check_int("bounded", b.size(), 3);
    check("bounded last", b[2], "c");
    d = new[3];
    d[1] = "x";
    d[2] = "a string of more than fifteen bytes";
    e = new[5](d);
    d = new[2](d);
    check_int("resized", d.size(), 2);
    check("kept", d[1], "x");
    check("initializer", e[2], "a string of more than fifteen bytes");
    check("new element", e[4], "");
    e = d;
    check_int("copy", e.size(), 2);
    check("copied", e[1], "x");
    q.delete();
    check_int("deleted all", q.size(), 0);
    p.push_back(1);
    p = {p, 5, p};
    check_int("packed append", p.size(), 3);
    check_int("packed appended", p[1], 5);
    #10;
    q.push_back("after");
    check("after a wait", q[0], "after");
    check("kept after a wait", d[1], "x");
  endtask

  task automatic associative();
    string a[int];
    string b[int];
    string c[byte];
    string d[int] = '{default: "dflt"};
    int k;
    byte kb;
    string walk;
    a[5] = "five";
    a[1] = "one";
    a[-3] = "minus three";
    a[9] = "a string of more than fifteen bytes";
    check_int("associative size", a.size(), 4);
    check("associative read", a[5], "five");
    check("missing key", a[2], "");
    a[1] = "ONE";
    walk = "";
    if (a.first(k)) begin
      walk = {walk, a[k]};
      while (a.next(k)) walk = {walk, ",", a[k]};
    end
    check("traversal", walk, "minus three,ONE,five,a string of more than fifteen bytes");
    a.delete(5);
    check_int("deleted key", a.exists(5), 0);
    check("after delete", a[9], "a string of more than fifteen bytes");
    a[7] = "seven";
    b = a;
    a[7] = "changed";
    check("copy is separate", b[7], "seven");
    c[-1] = "negative";
    c[100] = "hundred";
    if (c.last(kb)) check_int("signed byte keys", kb, 100);
    check("default", d[3], "dflt");
    check_int("default adds no key", d.size(), 0);
    d[3] = "three";
    b = d;
    check("copied default", b[8], "dflt");
    for (int i = 0; i < 50; i++) a[i * 3] = $sformatf("v%0d", i);
    check("grown", a[21], "v7");
    #10;
    check("kept after a wait", a[147], "v49");
    check("default kept", b[100], "dflt");
    a.delete();
    a[2] = "again";
    check_int("refilled", a.size(), 1);
  endtask

  task automatic string_keys();
    int a[string];
    int b[string];
    string s[string];
    string r[string];
    bit [7:0] two[string];
    string k;
    string walk;
    a["beta"] = 2;
    a["alpha"] = 1;
    a["gamma"] = 3;
    a[""] = 9;
    a["alphabet"] = 4;
    a["Zed"] = 5;
    a["\xff"] = 7;
    check_int("string keys", a.size(), 7);
    check_int("string key read", a["alpha"], 1);
    check_int("missing string key", a["missing"], 0);
    check_int("empty key", a[""], 9);
    check_int("exists", a.exists("beta"), 1);
    walk = "";
    if (a.first(k)) begin
      walk = {walk, "[", k, "]"};
      while (a.next(k)) walk = {walk, "[", k, "]"};
    end
    check("string order", walk, "[][Zed][alpha][alphabet][beta][gamma][\xff]");
    k = "b";
    if (a.prev(k)) check("prev of a missing key", k, "alphabet");
    k = "\xff";
    check_int("no next", a.next(k), 0);
    check("key unchanged", k, "\xff");
    a.delete("beta");
    check_int("deleted string key", a.exists("beta"), 0);
    b = a;
    a["alpha"] = 100;
    check_int("copy is separate", b["alpha"], 1);
    s["one"] = "uno";
    s["two"] = "dos";
    s["a key of more than fifteen bytes"] = "a value of more than fifteen bytes";
    check("string to string", s["two"], "dos");
    check("missing", s["nope"], "");
    check("long key", s["a key of more than fifteen bytes"], "a value of more than fifteen bytes");
    r = s;
    s["one"] = "changed";
    check("string copy is separate", r["one"], "uno");
    for (int i = 0; i < 60; i++) s[$sformatf("key%0d", i)] = $sformatf("val%0d", i);
    check_int("grown", s.size(), 63);
    check("grown element", s["key37"], "val37");
    s.delete("key37");
    check("deleted", s["key37"], "");
    two["x"] = 8'hff;
    check_int("two-state", two["x"], 255);
    check_int("two-state missing", two["y"], 0);
    #10;
    walk = "";
    if (r.first(k)) begin
      walk = {walk, k, "=", r[k], ";"};
      while (r.next(k)) walk = {walk, k, "=", r[k], ";"};
    end
    check("kept after a wait", walk,
      "a key of more than fifteen bytes=a value of more than fifteen bytes;one=uno;two=dos;");
    check_int("kept", a["alphabet"], 4);
    s.delete();
    check_int("deleted all", s.size(), 0);
  endtask

  initial begin
    queues();
    associative();
    string_keys();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_string_ops ====
// IEEE 1800-2023 6.16, 11.4.13: string variables of automatic tasks, held
// by the compiled kernel. Assignment, literals, concatenation (into a new
// string, appended to its first operand, and with the target as a later
// operand), equality, len(), indexing (out of range and unknown indices
// read 0), byte replacement (out of range and zero bytes leave the string
// unchanged), and strings kept across a suspension. 6.16.1-6.16.12: the
// string methods getc, putc, toupper, tolower, compare, icompare, substr,
// atoi, atohex, atooct, atobin, itoa, hextoa, octtoa and bintoa, with
// unknown and out-of-range arguments.
module sv_kernel_string_ops;
  int failures;

  task automatic check(input string what, input string got, input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\" want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  task automatic check_int(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic strings();
    string a;
    string b;
    string c;
    string e;
    integer unknown;
    int sum;
    a = "hello";
    b = a;
    c = {a, " ", b};
    check("concatenation", c, "hello hello");
    check_int("length", c.len(), 11);
    a = {a, a};
    check("appended to itself", a, "hellohello");
    b = {"<", b, ">", b};
    check("target as a later operand", b, "<hello>hello");
    check_int("equal", a == "hellohello", 1);
    check_int("not equal", a != c, 1);
    e = "";
    check_int("empty", e == "", 1);
    for (int i = 0; i < 40; i++) e = {e, "x"};
    check_int("grown", e.len(), 40);
    sum = 0;
    for (int i = 0; i < c.len(); i++) sum += c[i];
    check_int("bytes", sum, 1096);
    check_int("negative index", c[-1], 0);
    check_int("index past the end", c[99], 0);
    unknown = 'x;
    check_int("unknown index", c[unknown], 0);
    c[0] = "J";
    c[1] = 0;
    c[50] = "Q";
    check("replaced byte", c, "Jello hello");
    #10;
    check("kept across a wait", c, "Jello hello");
    check("kept appended", a, "hellohello");
    check_int("kept length", e.len(), 40);
  endtask

  task automatic methods();
    string s;
    string t;
    string n;
    integer unknown;
    int value;
    unknown = 'x;
    s = "Hello_World 123";
    check_int("getc", s.getc(0), 72);
    check_int("getc negative", s.getc(-1), 0);
    check_int("getc past the end", s.getc(15), 0);
    check_int("getc unknown", s.getc(unknown), 72);
    check("toupper", s.toupper(), "HELLO_WORLD 123");
    check("tolower", s.tolower(), "hello_world 123");
    t = s;
    t = t.toupper();
    check("toupper in place", t, "HELLO_WORLD 123");
    check_int("compare after", s.compare("Hello"), 1);
    check_int("compare equal", s.compare("Hello_World 123"), 0);
    check_int("compare before", s.compare("Hellp"), -1);
    check_int("compare shorter", s.compare("Hello_World 1234"), -1);
    check_int("icompare equal", s.icompare("HELLO_WORLD 123"), 0);
    check_int("icompare folds to lower case", s.icompare("hello^"), 1);
    check("substr", s.substr(6, 14), "World 123");
    check("substr reversed", s.substr(3, 2), "");
    check("substr negative", s.substr(-1, 2), "");
    check("substr past the end", s.substr(5, 15), "");
    check("substr unknown", s.substr(unknown, 3), "Hell");
    t = s;
    t = t.substr(6, 10);
    check("substr in place", t, "World");
    n = "-1_234xyz";
    value = n.atoi();
    check_int("atoi", value, -1234);
    n = "  42";
    value = n.atoi();
    check_int("atoi leading space", value, 0);
    n = "99999999999";
    value = n.atoi();
    check_int("atoi wraps", value, 1215752191);
    n = "ff_FFg";
    value = n.atohex();
    check_int("atohex", value, 65535);
    n = "777";
    value = n.atooct();
    check_int("atooct", value, 511);
    n = "1012";
    value = n.atobin();
    check_int("atobin", value, 5);
    value = -2147483648;
    n.itoa(value);
    check("itoa", n, "-2147483648");
    value = -255;
    n.hextoa(value);
    check("hextoa", n, "ffffff01");
    value = 8;
    n.octtoa(value);
    check("octtoa", n, "10");
    value = 5;
    n.bintoa(value);
    check("bintoa", n, "101");
    n.itoa(unknown);
    check("itoa unknown", n, "0");
    t = "abc";
    t.putc(1, "Z");
    t.putc(5, "Q");
    t.putc(-1, "Q");
    t.putc(0, 0);
    t.putc(2, unknown);
    t.putc(unknown, "Q");
    check("putc", t, "QZc");
    #10;
    check("kept after a wait", t, "QZc");
  endtask

  initial begin
    strings();
    methods();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_kernel_string_variables ====
// IEEE 1800-2023 6.16, 21.6, D.8: string variables of a module and of a
// package read and written in place by compiled kernel code (short and
// long values, the package's initializer and function, a nonblocking
// write maturing in the NBA region), $test$plusargs with no matching
// plusarg, and $reset_count/$reset_value of a first run.
package sv_kernel_string_variables_pkg;
  string greeting = {"hel", "lo"};
  string shared;
  function automatic string exclaim();
    return {greeting, "!"};
  endfunction
endpackage

module sv_kernel_string_variables;
  import sv_kernel_string_variables_pkg::*;
  int failures;
  string s;
  string u;
  string q;

  task automatic check(input string what, input string got, input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\" want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  task automatic check_int(input string what, input int got, input int want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  initial begin
    check("package initializer", greeting, "hello");
    s = "module";
    u = {s, "-", greeting};
    check("concatenated", u, "module-hello");
    s = "a string of more than fifteen bytes, quite long indeed";
    u = s;
    check_int("long length", u.len(), 54);
    shared = exclaim();
    check("package function", shared, "hello!");
    s = "";
    check_int("emptied", s.len(), 0);
    s <= "nonblocking";
    check("before the NBA region", u, "a string of more than fifteen bytes, quite long indeed");
    check_int("not yet", s.len(), 0);
    #1;
    check("after the NBA region", s, "nonblocking");
    q = "SV_KERNEL_STRING_VARIABLES_NOT_GIVEN";
    check_int("no plusarg", $test$plusargs(q), 0);
    check_int("no literal plusarg", $test$plusargs("SV_KERNEL_NOT_GIVEN"), 0);
    check_int("reset count", $reset_count, 0);
    check_int("reset value", $reset_value, 0);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_modport_export_batch89 ====
// Subroutines a modport exports (IEEE 1800-2017 25.7.3): a task given by
// its prototype in the modport and an `extern` interface function, both
// defined in the module connected through the exporting modport as
// `port.name`, and called through an instance's importing modport and
// through an interface port.
interface bus_if;
  logic [7:0] data;
  extern function logic [7:0] twice(input logic [7:0] v);
  modport provider(output data, export task put(input logic [7:0] v),
      export twice);
  modport consumer(input data, import task put(input logic [7:0] v),
      import twice);
endinterface

module provider_m(bus_if.provider port);
  task port.put(input logic [7:0] v);
    port.data = v + 8'd1;
  endtask
  function logic [7:0] port.twice(input logic [7:0] v);
    return v * 2;
  endfunction
endmodule

module user_m(bus_if.consumer port, output logic [7:0] seen);
  initial begin
    #1;
    port.put(8'd20);
    seen = port.twice(port.data);
  end
endmodule

module top;
  bus_if bif ();
  logic [7:0] seen;
  provider_m p (.port(bif.provider));
  user_m u (.port(bif.consumer), .seen(seen));
  bit ok = 1;

  initial begin
    bif.consumer.put(8'd4);
    if (bif.data != 8'd5) begin
      $display("FAIL put %0d", bif.data);
      ok = 0;
    end
    if (bif.consumer.twice(8'd7) != 8'd14) begin
      $display("FAIL twice");
      ok = 0;
    end
    #2;
    if (bif.data != 8'd21 || seen != 8'd42) begin
      $display("FAIL port %0d %0d", bif.data, seen);
      ok = 0;
    end
    if (ok) $display("PASS");
  end
endmodule


// ==== sv_module_items ====
// IEEE 1800-2017 6.20.6: a module-level const variable; 6.8: var with an
// implicit (logic) data type; A.1.10: an empty module item (`;`).
module sv_module_items;
  const int limit = 5;
  var logic [3:0] nibble;
  var flag;
  ;
  initial begin
    nibble = 4'd9;
    flag = 1'b1;
    if (limit == 5 && nibble == 4'd9 && flag === 1'b1 && $bits(flag) == 1)
      $display("PASS");
    else
      $display("FAIL");
  end
endmodule


// ==== sv_multiclock_sequence_batch96_20261025 ====
// Multiclocked sequences (IEEE 1800-2017 16.13.1): `##1 @(c)` continues at
// the first tick of c strictly after the end of the left operand, `##0 @(c)`
// at its first tick at or after it.
module multiclock_sequence_top;
  bit fast;
  bit slow;
  bit same;
  bit high = 1'b1;
  bit low;
  int strict_passes;
  int strict_first = -1;
  int overlap_passes;
  int overlap_first = -1;
  int failures;
  int failure_first = -1;
  int handover_passes;
  int handover_first = -1;
  logic out0;
  logic out1;

  // fast rises at 5, 15, 25, ...; same rises with it.
  always #5 fast = ~fast;
  always #5 same = ~same;
  // slow rises at 20, 60, 100, ...
  initial forever begin
    #10 slow = 1'b0;
    #10 slow = 1'b1;
    #20;
  end

  initial begin
    out0 = 1'b0;
    out1 = 1'b0;
  end
  always @(posedge fast) out0 <= 1'b1;
  always @(posedge slow) out1 <= 1'b1;

  // Both clocks tick together: `##1` moves to the next tick.
  assert property (@(posedge fast) high ##1 @(posedge same) high) begin
    strict_passes++;
    if (strict_first < 0) strict_first = $time;
  end

  // `##0` stays in the time step in which both clocks tick.
  assert property (@(posedge fast) high ##0 @(posedge same) high) begin
    overlap_passes++;
    if (overlap_first < 0) overlap_first = $time;
  end

  // The right operand fails at the first slow tick after each attempt.
  assert property (@(posedge fast) high ##1 @(posedge slow) low)
  else begin
    failures++;
    if (failure_first < 0) failure_first = $time;
  end

  // A fast check, then the first slow tick strictly after it.
  sequence handover;
    @(posedge fast) ##1 out0 ##1 @(posedge slow) out1;
  endsequence
  assert property (handover) begin
    handover_passes++;
    if (handover_first < 0) handover_first = $time;
  end else begin
  end

  initial begin
    #101;
    // fast attempts at 5..95: `##1` passes at 15..95, `##0` at 5..95.
    // Attempts at 5..55 fail at slow ticks 20 and 60 (6 failures), those
    // at 65..95 at slow tick 100 (4 failures).
    // handover: the attempt at 5 checks out0 at 15 (set at 5) and out1 at
    // slow tick 20 (out1 rises with it, so its sampled value is 0): it
    // fails. The attempt at 15 checks out0 at 25 and out1 at 60: it
    // passes, and so do the attempts at 25..45 (at 60) and 55..85 (at 100).
    if (strict_passes != 9 || strict_first != 15
        || overlap_passes != 10 || overlap_first != 5
        || failures != 10 || failure_first != 20
        || handover_passes != 8 || handover_first != 60) begin
      $display("strict %0d@%0d overlap %0d@%0d fail %0d@%0d handover %0d@%0d",
               strict_passes, strict_first, overlap_passes, overlap_first,
               failures, failure_first, handover_passes, handover_first);
      $fatal(1, "multiclocked sequence outcomes differ");
    end
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_mutable_index_callable_fold_batch58 ====
package b58_mutable_index_pkg;
  int selected_index = 0;
  parameter int fixed_index = 1;

  task automatic set_selected_index(input int value);
    selected_index = value;
  endtask

  function automatic int read_mutable_index();
    int values [0:1];
    values[0] = 10;
    values[1] = 20;
    values[selected_index] = 30;
    return values[0] + values[1];
  endfunction

  function automatic int read_mutable_index_transitive();
    return read_mutable_index();
  endfunction

  function automatic int read_fixed_index();
    int values [0:1];
    values[0] = 10;
    values[1] = 20;
    values[fixed_index] = 30;
    return values[0] + values[1];
  endfunction
endpackage

module b58_mutable_index_callable_fold;
  initial begin
    b58_mutable_index_pkg::set_selected_index(1);
    if (b58_mutable_index_pkg::read_mutable_index() != 40)
      $fatal(1, "mutable external index was folded at its initializer");
    if (b58_mutable_index_pkg::read_mutable_index_transitive() != 40)
      $fatal(1, "transitive mutable callable read was folded");
    if (b58_mutable_index_pkg::read_fixed_index() != 40)
      $fatal(1, "constant parameter index changed callable result");
    $display("PASS");
  end
endmodule


// ==== sv_nested_element_patterns ====
// An assignment pattern written to an element of a nested container: of a
// variable, an automatic variable or a class property (IEEE 1800-2017 7.2.2,
// 7.4.5, 7.8, 10.9.2).
module sv_nested_element_patterns;
  typedef struct {
    int state;
    bit ret;
    string text;
  } info_t;

  class key;
  endclass

  class store;
    info_t by_key[key][key][int];
    info_t fixed[2][int];

    function bit visit(key l, key r, int p);
      info_t old;
      if (!by_key.exists(l) || !by_key[l].exists(r) || !by_key[l][r].exists(p)) begin
        by_key[l][r][p] = '{1, 0, "started"};
        return 0;
      end
      old = by_key[l][r][p];
      by_key[l][r][p] = '{state: old.state + 1, ret: 1, text: "finished"};
      return by_key[l][r][p].state == 2 && by_key[l][r][p].ret
        && by_key[l][r][p].text == "finished" && old.text == "started";
    endfunction
  endclass

  info_t module_map[int][int];
  info_t module_array[2][3];

  initial begin
    automatic info_t map[string][int];
    automatic store s = new;
    automatic key a = new, b = new;
    automatic bit ok = 1;
    if (s.visit(a, b, 1) || !s.visit(a, b, 1) || s.visit(b, a, 1) || s.by_key.size() != 2) begin
      $display("FAIL property");
      ok = 0;
    end
    s.fixed[1][5] = '{default: 0, text: "x"};
    map["k"][4] = '{6, 0, "y"};
    module_map[1][2] = '{5, 1, "z"};
    module_map[1][3] <= '{9, 1, "nb"};
    module_array[1][2] = '{7, 1, "w"};
    #1;
    if (s.fixed[1][5].text != "x" || s.fixed[0].size() != 0 || map["k"][4].state != 6
        || map["k"][4].text != "y" || module_map[1][2].text != "z"
        || module_map[1][3].state != 9 || module_array[1][2].text != "w"
        || module_array[0][2].state != 0) begin
      $display("FAIL elements");
      ok = 0;
    end
    if (ok)
      $display("PASS");
  end
endmodule


// ==== sv_net_data_types ====
// IEEE 1800-2017 6.7.1: a net declaration with an explicit 4-state data
// type (wire logic, wire integer), and the vectored/scalared keywords.
module sv_net_data_types;
  logic [7:0] source = 8'h5a;
  wire logic [7:0] copy = source;
  wire integer negative = -5;
  wire scalared [3:0] low = source[3:0];
  tri vectored [3:0] high = source[7:4];
  wire logic bit0;
  assign bit0 = source[1];

  initial begin
    static int failures = 0;
    #1;
    if (copy !== 8'h5a) failures++;
    if (negative != -5 || $bits(negative) != 32) failures++;
    if (low !== 4'ha || high !== 4'h5) failures++;
    if (bit0 !== 1'b1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== b58_nonansi_empty_selected_ports_20261013 ====
// IEEE 1800-2017 23.2.2.1: non-ANSI selected port references and ordered
// positional connections preserve empty header slots; 23.3.2.4: wildcard
// connection associates named ports without inventing a name for an empty slot.
module b58_nonansi_empty_selected_ports_20261013;
  reg [7:0] data;
  reg dummy_1;
  reg dummy_2;
  wire [7:0] open_result;
  wire [7:0] expression_result;
  wire [7:0] result;

  b58_nonansi_selected_child u_open(
      dummy_1, , data, dummy_2, open_result, );
  b58_nonansi_selected_child u_expression(
      dummy_1, dummy_2, data, dummy_2, expression_result, dummy_1);
  b58_nonansi_selected_child u_wildcard(.*);

  initial begin
    data = 8'ha5;
    dummy_1 = 1'b0;
    dummy_2 = 1'b1;
    #1;
    if (open_result !== 8'ha5
        || expression_result !== 8'ha5
        || result !== 8'ha5) begin
      $fatal(1, "non-ANSI selected port positions changed");
    end
    $display("PASS");
  end
endmodule

module b58_nonansi_selected_child(dummy_1, , data[7:0], dummy_2,
                                  result[7:0],);
  input dummy_1;
  input [7:0] data;
  input dummy_2;
  output [7:0] result;
  assign result = data;
endmodule


// ==== sv_operand_signedness ====
// IEEE 1800-2017 11.8.1/11.8.2: an operation is signed only when all of its
// operands are, and its context-determined operands extend by that
// signedness; 23.3.3.7: a port read keeps its declared signedness;
// 23.2.2.1: `int i; output i;` is one port with the earlier data type;
// 6.20.2: a typed parameter converts a name default; 5.7.1: a leading x/z
// digit fills a parameter value; 13.4.1: an unassigned 4-state function
// result is x; 6.21: a module lifetime is its tasks' default lifetime;
// 5.9: a string literal assigns eight bits per character; 11.6.1: the
// exponent of ** does not change how its base extends.
module sv_operand_signedness_child(a, b, w, o1, o2, wbits);
  input [7:0] a;
  input signed [7:0] b;
  int w;
  output w;
  output [15:0] o1, o2;
  output [7:0] wbits;
  wire signed [7:0] a;
  assign o1 = a;
  assign o2 = b + 16'sd0;
  assign wbits = $bits(w);
  initial w = 7;
endmodule

module automatic sv_operand_signedness;
  parameter A_ONE = '1;
  parameter [3:0] A_W4 = A_ONE;
  parameter int A_INT = A_ONE;
  parameter [1:0] TWO_Z = 2'b?;
  localparam X4 = 4'bx;
  struct packed { logic e0; logic [1:0] e1; logic [3:0] e2; } fields;
  int failures = 0;
  reg [7:0] u;
  reg signed [3:0] s, s2;
  reg [7:0] r8;
  reg [15:0] r16;
  reg [7:0] actual = 8'hff;
  bit [8*14:1] text;
  reg [31:0] pair;
  reg signed [128:0] power;
  reg [31:0] exponent = 63;
  integer base = -2;
  wire [15:0] o1, o2;
  wire [31:0] w;
  wire [7:0] wbits;

  sv_operand_signedness_child child(actual, actual, w, o1, o2, wbits);

  function integer no_result();
  endfunction

  function logic [3:0] maybe(input x);
    if (x) maybe = 1;
  endfunction

  task accumulate(input integer value, output integer result);
    int total = 1;
    total = total + value;
    result = total;
  endtask

  task check(input [63:0] got, input [63:0] expected, input string what);
    if (got !== expected) begin
      $display("FAIL %s: got %h expected %h", what, got, expected);
      failures++;
    end
  endtask

  initial begin
    integer result;
    integer seed;
    u = 8'd3;
    s = -4'sd1;
    s2 = -4'sd2;
    r8 = u + s;
    check(r8, 8'h12, "mixed add");
    r8 = u + (s + s2);
    check(r8, 8'h20, "nested mixed add");
    r8 = s + s2;
    check(r8, 8'hfd, "signed add");
    check(u == s, 0, "mixed equality");
    check(s < u, 0, "mixed compare");
    r8 = u + -s;
    check(r8, 8'hf4, "unary minus");
    r16 = u + (s <<< 1);
    check(r16, 16'h0021, "shift operand");
    r16 = u * s;
    check(r16, 16'h002d, "mixed multiply");
    check($bits(A_W4), 4, "ranged parameter width");
    check(A_W4, 4'b0001, "ranged parameter value");
    check($bits(A_INT), 32, "int parameter width");
    check(TWO_Z === 2'bzz, 1, "z parameter fill");
    check($bits(X4), 4, "x parameter width");
    check(X4 === 4'bxxxx, 1, "x parameter value");
    check($bits(fields.e1), 2, "member bits");
    check($bits(fields.e2), 4, "member bits");
    check(no_result() === 32'bx, 1, "empty function result");
    check(maybe(0) === 4'bx, 1, "unassigned function result");
    accumulate(2, result);
    accumulate(3, result);
    check(result, 4, "automatic task in automatic module");
    check($dist_uniform(seed, 10, 0), 10, "dist_uniform start >= end");
    text = "Test";
    check(text[32:1], 32'h54657374, "string literal");
    check(text[64:33], 0, "string literal zero fill");
    pair = "ab";
    check(pair, 32'h00006162, "two-character literal");
    power = base ** exponent;
    check(power[63:0], 64'h8000000000000000, "power base sign");
    check(power[128:64], {65{1'b1}}, "power base sign extension");
    #1;
    check(o1, 16'hffff, "redeclared signed port");
    check(o2, 16'hffff, "signed input port");
    check(wbits, 32, "port declared after type");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_package_class_handles ====
// A class handle, and an array of class handles, that a package declares: constructed, copied and
// read through an import and through the package's name (IEEE 1800-2017 8.4, 8.7, 8.12, 26.3).
package sv_package_class_handles_pkg;
  class part;
    int count;
    int queue[$];
    string text;
    function new(int value = 1);
      count = value;
    endfunction
    function int get();
      return count;
    endfunction
  endclass
  part one;
  part row[2];
  part list[$];
  part named[string];
endpackage

module sv_package_class_handles;
  import sv_package_class_handles_pkg::*;
  int failures = 0, total;

  function automatic void check(int actual, int expected, string what);
    if (actual != expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  initial begin
    automatic part copy;
    one = new;
    check(one.count, 1, "imported, default");
    one = new(5);
    check(one.get(), 5, "imported, argument");
    sv_package_class_handles_pkg::one = new(6);
    check(sv_package_class_handles_pkg::one.get(), 6, "scoped");
    sv_package_class_handles_pkg::one = sv_package_class_handles_pkg::part::new(7);
    check(sv_package_class_handles_pkg::one.count, 7, "typed constructor");
    one.queue.push_back(8);
    one.queue.push_back(9);
    check(one.queue.size(), 2, "queue member size");
    check(one.queue[1], 9, "queue member element");
    one.text = "text";
    check(one.text.len(), 4, "string member");
    copy = new one;
    one.count = 70;
    check(copy.count, 7, "shallow copy");
    row[1] = new(3);
    check(row[1].count, 3, "array element member");
    check(row[1].get(), 3, "array element method");
    list.push_back(one);
    list.push_back(row[1]);
    check(list[0].count, 70, "queue element member");
    check(list[1].get(), 3, "queue element method");
    named["copy"] = copy;
    check(named["copy"].count, 7, "associative element member");
    foreach (list[i]) total += list[i].count;
    check(total, 73, "foreach");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_package_handle_initializers ====
// A package class handle is initialized by any expression, in declaration
// order, before the first process runs (IEEE 1800-2017 6.21, 8.7).
package sv_package_handle_initializers_pkg;
  class root;
    static local root one;
    int value = 7;
    static function root get();
      if (one == null) one = new;
      return one;
    endfunction
  endclass

  class pool #(type T = int);
    static local pool#(T) one;
    static function pool#(T) get();
      if (one == null) one = new;
      return one;
    endfunction
  endclass

  typedef pool#(int) int_pool;

  function automatic root find();
    return root::get();
  endfunction

  const root top = root::get();
  root without_arguments = root::get;
  const pool#(byte) bytes = pool#(byte)::get();
  int_pool ints = int_pool::get();
  root called = find();
  root copied = called;
  root chosen = (copied == null) ? null : copied;
  root fresh = new;
  int number = top.value + 1;
endpackage

module sv_package_handle_initializers;
  import sv_package_handle_initializers_pkg::*;
  initial begin
    if (top != null && top == root::get() && without_arguments == top
        && bytes == pool#(byte)::get() && ints == pool#(int)::get()
        && called == top && copied == top && chosen == top
        && fresh != null && fresh != top && number == 8)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d", top == null, bytes == null, ints == null,
        called == null, chosen == null, number);
  end
endmodule


// ==== sv_package_module_variable_identity_batch58 ====
package b58_package_module_variable_identity_pkg;
  logic [3:0] v = 4'h0;
  function automatic logic [3:0] get_v();
    return v;
  endfunction
endpackage

module b58_package_module_variable_identity;
  logic [7:0] v;
  initial begin
    v = 8'h05;
    if (b58_package_module_variable_identity_pkg::get_v() !== 4'h0)
      $fatal(1, "package getter read same-named module variable");
    b58_package_module_variable_identity_pkg::v = 4'h9;
    if (b58_package_module_variable_identity_pkg::get_v() !== 4'h9)
      $fatal(1, "package getter did not read package storage");
    if (v !== 8'h05)
      $fatal(1, "package write changed same-named module variable");
    $display("PASS");
    $finish;
  end
endmodule
