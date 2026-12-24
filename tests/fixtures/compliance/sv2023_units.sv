// fsim: top=bf_sv_string_change_events top=bf_sv_string_element_events top=bf_sv_string_element_methods top=bf_sv_string_element_port_actuals top=bf_sv_string_event_chain top=bf_sv_string_method_argument_effects top=top_c2 top=top_c4 top=sv_constraint_operand_types std=2023
// SPDX-License-Identifier: Apache-2.0
// Topic file: 9 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== bf_sv_string_change_events ====
// IEEE 1800-2023 9.4.2: any change of a string variable is an event, however
// it is written: blocking, nonblocking, by a method, by $sscanf or $sformat,
// through an output port, or through an output or ref argument. A write of the
// same value is none. 9.2.2.2.1, 10.3.2: always_comb and a continuous
// assignment run again when a string they read changes, also one that a
// function they call reads.
module bf_sv_string_change_events_writer(output string o);
  initial begin
    #20 o = "port";
    #1 o = "port";
    #1 o = "again";
  end
endmodule

module bf_sv_string_change_events;
  string s, o, unused;
  int events = 0, port_events = 0, combs = 0;
  int n, length, code;
  wire [31:0] w = s.len();
  bf_sv_string_change_events_writer u(.o(o));

  function automatic int text_length();
    return s.len();
  endfunction
  task automatic put(output string t, input string v);
    t = v;
  endtask
  task automatic by_ref(ref string t, input string v);
    t = v;
  endtask

  always @(s) events++;
  always @(o) port_events++;
  always_comb begin n = s.len(); combs++; end
  always_comb length = text_length();

  task automatic check(int expected, string what);
    #1;
    if (events != expected) $fatal(1, "%s: %0d events, not %0d", what, events, expected);
    if (n != s.len() || length != s.len() || w != s.len())
      $fatal(1, "%s: lengths %0d %0d %0d of [%s]", what, n, length, w, s);
  endtask

  initial begin
    #1;
    s = "a"; check(1, "blocking");
    s = "a"; check(1, "same value");
    s <= "bcd"; check(2, "nonblocking");
    s <= "bcd"; check(2, "nonblocking same value");
    code = $sscanf("word 7", "%s", s); check(3, "$sscanf");
    $sformat(s, "%0d", 12345); check(4, "$sformat");
    s.putc(0, "x"); check(5, "putc");
    s.itoa(77); check(6, "itoa");
    put(s, "output"); check(7, "output argument");
    by_ref(s, "reference"); check(8, "ref argument");
    unused = "other"; check(8, "another string");
    #20;
    if (port_events != 2) $fatal(1, "port: %0d events", port_events);
    $display("PASS");
    $finish;
  end
endmodule


// ==== bf_sv_string_element_events ====
// IEEE 1800-2023 9.4.2: @(p[i]) and @(s) of a string port connected to one
// element of an array (23.3.3.5) wait for a change of that element's value: a
// change of another element is no event. 9.2.2.2.1: always_comb follows the
// elements it reads.
module bf_sv_string_element_events_in(input string s);
  int n, events = 0;
  always_comb n = s.len();
  always @(s) events++;
endmodule

module bf_sv_string_element_events_out(output string s);
  initial #50 s = "driven";
endmodule

module bf_sv_string_element_events;
  string p[2];
  string q[2];
  int first = 0, second = 0, driven = 0, total, waited = 0;
  bf_sv_string_element_events_in u[0:1](.s(p));
  bf_sv_string_element_events_out x[0:1](.s(q));
  always @(p[0]) first++;
  always @(p[1]) second++;
  always @(q[1]) driven++;
  always_comb total = p[0].len() + 10 * p[1].len();
  initial begin wait (p[1] == "longer"); waited = 1; end

  task automatic check(int a, int b, string what);
    #1;
    if (first != a || second != b || u[0].events != a || u[1].events != b)
      $fatal(1, "%s: events %0d %0d, ports %0d %0d", what, first, second,
        u[0].events, u[1].events);
    if (u[0].n != p[0].len() || u[1].n != p[1].len()
        || total != p[0].len() + 10 * p[1].len())
      $fatal(1, "%s: lengths %0d %0d %0d", what, u[0].n, u[1].n, total);
  endtask

  initial begin
    #1;
    p[0] = "zero"; check(1, 0, "first");
    p[1] = "one"; check(1, 1, "second");
    p[1] = "one"; check(1, 1, "same value");
    p[1] = "longer"; check(1, 2, "second again");
    if (!waited) $fatal(1, "wait on an element");
    p = '{"zero", "bc"}; check(1, 3, "whole array, one element");
    p = '{"a", "b"}; check(2, 4, "whole array");
    #50;
    if (driven != 1 || q[0] != "driven" || q[1] != "driven")
      $fatal(1, "driven elements: %0d [%s] [%s]", driven, q[0], q[1]);
    $display("PASS");
    $finish;
  end
endmodule


// ==== bf_sv_string_element_methods ====
// IEEE 1800-2023 6.16.2, 6.16.11 to 6.16.15, 7.4, 7.8, 7.10: the string
// methods that change their string take an element of an unpacked array, a
// queue or an associative array, as they take a string variable; the
// element's index is evaluated once (KF-1219-9).
module bf_sv_string_element_methods;
  string a[4];
  string m[2][3];
  string q[$];
  string aa[string];
  string d[];
  int calls = 0;
  int errors = 0;

  function automatic int next(int v);
    calls++;
    return v;
  endfunction

  task automatic check(string got, string want);
    if (got != want) begin
      errors++;
      $display("FAIL got '%s' want '%s'", got, want);
    end
  endtask

  task automatic local_array();
    string t[3];
    for (int i = 0; i < 3; i++) begin
      t[i] = "abc";
      t[i].putc(i, "X");
    end
    check(t[0], "Xbc");
    check(t[1], "aXc");
    check(t[2], "abX");
  endtask

  initial begin
    foreach (a[i]) a[i] = "hello";
    a[2].putc(0, "J");
    a[next(1)].putc(4, "!");
    a[3].putc(5, "Z");
    a[3].putc(-1, "Z");
    a[3].putc(0, 8'h00);
    check(a[0], "hello");
    check(a[1], "hell!");
    check(a[2], "Jello");
    check(a[3], "hello");
    if (calls != 1) begin errors++; $display("FAIL calls %0d", calls); end
    a[0].itoa(-42);
    a[1].hextoa(255);
    a[2].octtoa(8);
    a[3].bintoa(5);
    check(a[0], "-42");
    check(a[1], "ff");
    check(a[2], "10");
    check(a[3], "101");
    m[1][2] = "row";
    m[1][2].putc(1, "a");
    m[0][next(1)].itoa(7);
    check(m[1][2], "raw");
    check(m[0][1], "7");
    check(m[0][0], "");
    q = '{"one", "two"};
    q[1].putc(0, "T");
    q[$].putc(2, "0");
    check(q[1], "Tw0");
    aa["k"] = "value";
    aa["k"].putc(0, "V");
    aa["n"].itoa(12);
    check(aa["k"], "Value");
    check(aa["n"], "12");
    d = new[2];
    d[1] = "dyn";
    d[1].putc(1, "Y");
    check(d[1], "dYn");
    local_array();
    if (errors == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== bf_sv_string_element_port_actuals ====
// IEEE 1800-2023 23.3.3.2, 23.3.3.5, 7.4.5: a string port connected to one
// element of an array of strings is that element, in an array of any
// direction and number of dimensions; an instance array connected to a row
// takes one element of it per instance, leftmost first.
module bf_sv_string_element_port_actuals_in(input string s, output int n);
  always_comb n = s.len();
endmodule

module bf_sv_string_element_port_actuals_out #(parameter string TEXT = "")
    (output string s);
  initial #1 s = TEXT;
endmodule

module bf_sv_string_element_port_actuals_ref(ref string s);
  initial #2 s = {s, "+"};
endmodule

module bf_sv_string_element_port_actuals;
  parameter int K = 2;
  string up[3], down[3:1], m[2][3], r[2];
  int n_up, n_down, n_m, n_row[3], n_gen[3];
  bf_sv_string_element_port_actuals_in a(.s(up[1]), .n(n_up));
  bf_sv_string_element_port_actuals_in b(.s(down[K + 1]), .n(n_down));
  bf_sv_string_element_port_actuals_in c(.s(m[1][2]), .n(n_m));
  bf_sv_string_element_port_actuals_in row[0:2](.s(m[0]), .n(n_row));
  for (genvar g = 0; g < 3; g++) begin : gen
    bf_sv_string_element_port_actuals_in e(.s(up[g]), .n(n_gen[g]));
  end
  bf_sv_string_element_port_actuals_out #("driven") o(.s(m[1][0]));
  bf_sv_string_element_port_actuals_ref f(.s(r[1]));

  initial begin
    up = '{"a", "bb", "ccc"};
    down[3] = "three"; down[1] = "x";
    m[0][0] = "1"; m[0][1] = "22"; m[0][2] = "333";
    m[1][1] = "untouched"; m[1][2] = "4444";
    r = '{"left", "right"};
    #1;
    if (n_up != 2 || n_down != 5 || n_m != 4) $fatal(1, "one: %0d %0d %0d", n_up, n_down, n_m);
    if (n_row[0] != 1 || n_row[1] != 2 || n_row[2] != 3)
      $fatal(1, "row: %0d %0d %0d", n_row[0], n_row[1], n_row[2]);
    if (n_gen[0] != 1 || n_gen[1] != 2 || n_gen[2] != 3)
      $fatal(1, "generate: %0d %0d %0d", n_gen[0], n_gen[1], n_gen[2]);
    up[1] = "changed"; down[3] = "";
    #2;
    if (n_up != 7 || n_gen[1] != 7 || n_down != 0) $fatal(1, "change: %0d %0d %0d", n_up, n_gen[1], n_down);
    if (m[1][0] != "driven" || m[1][1] != "untouched") $fatal(1, "output: [%s] [%s]", m[1][0], m[1][1]);
    if (r[1] != "right+" || r[0] != "left") $fatal(1, "ref: [%s] [%s]", r[0], r[1]);
    $display("PASS");
    $finish;
  end
endmodule


// ==== bf_sv_string_event_chain ====
// IEEE 1800-2023 4.3, 9.4.2: a change of a string is an event of the time step
// that makes it, also when the process that stores it was itself woken by a
// string's event, or ran at time 0. The same holds for an array of strings.
module bf_sv_string_event_chain;
  string s, x, y, c;
  string sa[2], sb[2];
  logic a = 0;
  int errors = 0, seen_x = 0, seen_y = 0, seen_c = 0, seen_sb = 0;
  realtime at_x = -1, at_y = -1, at_c = -1, at_sb = -1;

  always @(s) x = {s, "+"};
  always @(x) begin seen_x++; at_x = $realtime; end
  always_comb y = {x, "!"};
  always @(y) begin seen_y++; at_y = $realtime; end
  always_comb c = a ? "one" : "zero";
  always @(c) begin seen_c++; at_c = $realtime; end
  always @(sa) sb[1] = {sa[0], "-"};
  always @(sb) begin seen_sb++; at_sb = $realtime; end

  task check(string what, realtime got, realtime want);
    if (got != want) begin
      $display("FAIL: %s at %0t, expected %0t", what, got, want);
      errors++;
    end
  endtask

  initial begin
    #5 s = "a";
    #2;
    check("x", at_x, 5);
    check("y", at_y, 5);
    #3 sa[0] = "b";
    #2;
    check("sb", at_sb, 10);
    #3 a = 1;
    #2;
    check("c", at_c, 15);
    #3 s = "last";
  end

  // Nothing else happens after the last change: its events must not be lost.
  final begin
    check("last x", at_x, 20);
    check("last y", at_y, 20);
    if (seen_x != 2 || seen_c < 1 || seen_sb != 1 || x != "last+" || y != "last+!" || sb[1] != "b-") begin
      $display("FAIL: %0d %0d %0d %0d %s %s %s", seen_x, seen_y, seen_c, seen_sb, x, y, sb[1]);
      errors++;
    end
    if (errors == 0) $display("PASS");
  end
endmodule


// ==== bf_sv_string_method_argument_effects ====
// IEEE 1800-2023 6.16, 13.4.1: the arguments of a string method that changes
// its string are evaluated first, so what their functions write stays: in
// the string itself, in another element of its array, and in the array's
// size. An index of the element is evaluated once, before them.
module bf_sv_string_method_argument_effects;
  string a[4], m[2][3], q[$], aa[string], nest[2][$], s;
  int calls, i, bad;

  function automatic int in_array(int v); a[2] = "TWO"; calls++; return v; endfunction
  function automatic int in_same(int v); a[1] = "new"; return v; endfunction
  function automatic int in_matrix(int v); m[1][2] = "mm"; return v; endfunction
  function automatic int in_queue(int v); q.push_back("pushed"); return v; endfunction
  function automatic int in_keys(int v); aa["other"] = "o"; return v; endfunction
  function automatic int in_nested(int v); nest[1].push_back("n2"); nest[0].push_back("z"); return v; endfunction
  function automatic int in_string(int v); s = "other"; return v; endfunction
  function automatic int moves(int v); i = 3; return v; endfunction
  function automatic int once(); calls++; return 1; endfunction

  task automatic check(string what, string got, string want);
    if (got != want) begin
      $display("%s: '%s', not '%s'", what, got, want);
      bad++;
    end
  endtask

  initial begin
    a[1] = "0"; a[1].putc(in_array(0), "c");
    check("array element", {a[0], "/", a[1], "/", a[2], "/", a[3]}, "/c/TWO/");
    a[1] = "old"; a[1].putc(in_same(0), "N");
    check("same element", a[1], "New");
    a[2] = ""; a[1].itoa(in_array(42));
    check("itoa", {a[1], a[2]}, "42TWO");
    m[0][1] = "xy"; m[0][1].putc(1, in_matrix(8'("z")));
    check("matrix", {m[0][1], m[1][2]}, "xzmm");
    q.push_back("0"); q[0].putc(in_queue(0), "c");
    check("queue", $sformatf("%0d%s%s", q.size(), q[0], q[1]), "2cpushed");
    q[$].putc(0, "P");
    check("last of a queue", q[1], "Pushed");
    aa["k"] = "kk"; aa["k"].putc(in_keys(1), "c");
    check("associative", $sformatf("%0d%s%s", aa.num(), aa["k"], aa["other"]), "2kco");
    nest[1].push_back("n1"); nest[1][0].putc(in_nested(1), "X");
    check("nested", $sformatf("%0d%0d%s%s", nest[0].size(), nest[1].size(), nest[1][0], nest[1][1]), "12nXn2");
    s = "first"; s.putc(in_string(0), "O");
    check("variable", s, "Other");
    i = 0; a[0] = "aa"; a[3] = "dd"; a[i].putc(moves(0), "I");
    check("index before arguments", {a[0], a[3]}, "Iadd");
    calls = 0; a[once()].hextoa(255);
    check("index once", $sformatf("%0d%s", calls, a[1]), "1ff");
    if (bad == 0) $display("PASS"); else $fatal(1, "%0d wrong", bad);
    $finish;
  end
endmodule


// ==== m45_sv_class_param_property_through_handle ====
// IEEE 1800-2023 8.25, 7.4, 7.10, 8.4: an unpacked array property declared
// with a class parameter has, in each specialization, the type that
// specialization's parameters give it: `T items[N]` of `box #(byte, 2)`
// holds two bytes. Reached through a handle of each specialization (and
// through a derived class's handle), it is read and written element by
// element, as a whole by an assignment pattern, and through its array
// methods; specializations of one class coexist, each with its own type.
// Values verified on Vivado xsim 2025.2.1.
class box_c1 #(type T = int, int N = 3);
  T items[N];
  T q[$];
  T d[];
  T a[int];
endclass
class sized #(int N = 3);
  int items[N];
endclass
class kind #(type T = int);
  T items[3];
endclass
class derived extends box_c1 #(shortint, 4);
  function int last();
    return items[3];
  endfunction
endclass
module top_c2;
  int failures;
  initial begin
    static box_c1 #(byte, 2) narrow = new;
    static box_c1 #(int) wide = new;
    static box_c1 narrow_default = new;
    static sized #(5) five = new;
    static sized three = new;
    static kind #(byte) bytes = new;
    static kind #(logic [11:0]) twelve = new;
    static derived sub = new;
    // Element writes keep the element type (byte wraps, signed).
    narrow.items[1] = 8'd200;
    wide.items[2] = 30;
    narrow_default.items[2] = 31;
    if (narrow.items[1] != -56) failures++;
    if (wide.items[2] != 30) failures++;
    if (narrow_default.items[2] != 31) failures++;
    if ($size(narrow.items) != 2 || $size(wide.items) != 3) failures++;
    if ($bits(narrow.items[0]) != 8 || $bits(wide.items[0]) != 32) failures++;
    // A whole-array assignment pattern takes the specialization's size.
    narrow.items = '{8'sd5, -8'sd1};
    if (narrow.items[0] != 5 || narrow.items[1] != -1) failures++;
    // A value parameter sizes the array.
    five.items[4] = 44;
    three.items[2] = 22;
    if (five.items[4] != 44 || $size(five.items) != 5) failures++;
    if (three.items[2] != 22 || $size(three.items) != 3) failures++;
    // A type parameter alone.
    bytes.items[0] = 8'hff;
    twelve.items[1] = 12'habc;
    if (bytes.items[0] != -1 || $bits(bytes.items[0]) != 8) failures++;
    if (twelve.items[1] != 12'habc || $bits(twelve.items[1]) != 12) failures++;
    // Queue, dynamic and associative arrays of a type parameter.
    narrow.q.push_back(8'd129);
    narrow.q.push_back(8'd2);
    narrow.d = new[3];
    narrow.d[2] = 8'd130;
    narrow.a[7] = 8'd131;
    if (narrow.q.size() != 2 || narrow.q[0] != -127 || narrow.q[1] != 2)
      failures++;
    if (narrow.d.size() != 3 || narrow.d[2] != -126) failures++;
    if (narrow.a[7] != -125 || !narrow.a.exists(7)) failures++;
    if (narrow.q.sum() != -125) failures++;
    // An inherited property has the base specialization's type.
    sub.items[3] = 16'h8001;
    if (sub.last() != -32767 || $size(sub.items) != 4) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
`resetall

// ==== m45_sv_kept_foreach ====
// IEEE 1800-2023 12.7.3, 12.8, 20.7, 7.9.4, 7.9.5, 6.16: a foreach statement
// over several positions is one statement, its body written once. Each
// position iterates from $left to $right of its dimension (an associative
// one with first()/next(), a string over its characters); an omitted loop
// variable iterates no dimension; a break ends the whole statement, a
// continue goes on with the innermost position. Loop variables are int,
// or the index type of an associative position, in every specialization
// and in a constant function.
// Values verified on Vivado xsim 2025.2.1, with `foreach (names[i, k])`
// written as `foreach (names[i]) for (int k = 0; k < names[i].len(); k++)`:
// xsim runs k past the end of a string selected from an array (in both
// `names[i, k]` and `foreach (names[i][k])`), against 12.7.3.
class box_c3 #(type T = int, int N = 3);
  T items[N];
  function string walk();
    string text;
    foreach (items[i]) text = {text, $sformatf("%0d:%0d ", i, items[i])};
    return text;
  endfunction
endclass
class grid;
  int cells[2][3];
  int keyed[string][int];
  function int total();
    foreach (cells[r, c]) total += cells[r][c] * (r + 1);
  endfunction
  function string keys();
    foreach (keyed[s, k]) keys = {keys, $sformatf("%s%0d ", s, k)};
  endfunction
endclass
function automatic int weighted();
  int m[1:0][0:2];
  int sum;
  foreach (m[i, j]) m[i][j] = i * 10 + j;
  foreach (m[i, j]) begin
    if (j == 1) continue;
    sum += m[i][j];
  end
  return sum;
endfunction
module top_c4;
  localparam int W = weighted();
  int failures;
  string seen;
  int down[1:0][0:2];
  int q[$][2];
  string names[2];
  int by_key[string][int];
  byte seen_bytes[$];
  initial begin
    static box_c3 #(byte, 2) narrow = new;
    static box_c3 #(int) wide = new;
    static grid g = new;
    // Directions per dimension: [1:0] counts down, [0:2] up.
    foreach (down[i, j]) seen = {seen, $sformatf("%0d%0d ", i, j)};
    // An omitted position iterates nothing; j runs over dimension 2.
    foreach (down[, j]) seen = {seen, $sformatf("o%0d ", j)};
    q = '{'{1, 2}, '{3, 4}, '{5, 6}};
    foreach (q[, j]) seen = {seen, $sformatf("p%0d ", j)};
    // A break in the inner position ends the statement.
    foreach (q[i, j]) begin
      if (q[i][j] == 4) break;
      seen = {seen, $sformatf("b%0d ", q[i][j])};
    end
    // A continue goes on with the next inner index.
    foreach (q[i, j]) begin
      if (j == 0) continue;
      seen = {seen, $sformatf("c%0d ", q[i][j])};
    end
    names = '{"ab", "c"};
    foreach (names[i, k]) seen = {seen, $sformatf("%0d%0d%s ", i, k, names[i][k])};
    by_key["x"][2] = 1; by_key["x"][1] = 1; by_key["w"][7] = 1;
    foreach (by_key[s, k]) seen = {seen, $sformatf("%s%0d ", s, k)};
    narrow.items = '{8'sd5, -8'sd1};
    wide.items = '{10, 20, 30};
    seen = {seen, narrow.walk(), wide.walk()};
    g.cells = '{'{1, 2, 3}, '{4, 5, 6}};
    g.keyed["a"][3] = 1; g.keyed["a"][1] = 1;
    seen = {seen, $sformatf("t%0d ", g.total()), g.keys()};
    if (W != 10 + 12 + 0 + 2) failures++;
    if (seen != {"10 11 12 00 01 02 o0 o1 o2 p0 p1 b1 b2 b3 c2 c4 c6 ",
                 "00a 01b 10c w7 x1 x2 0:5 1:-1 0:10 1:20 2:30 t36 a1 a3 "})
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d W %0d seen '%s'", failures, W, seen);
  end
endmodule
`resetall

// ==== sv_constraint_operand_types ====
// IEEE 1800-2023 18.5: the expressions of a constraint follow the general
// expression rules. 11.6.1, 11.8.2: every operand of `==` has the width and
// the sign of the whole comparison; 5.7.1: '1 fills it; 6.24.1: a cast's
// operand is not cut before it is computed. 18.5.3: a dist item is compared
// with its subject, so one that it cannot equal weights nothing. 18.3, 18.4:
// a state variable keeps its value and an enumeration takes its members
// only. The three forms (class, with, std::randomize) agree. The answers are
// computed by hand from the standard.
class sv_constraint_types #(int U = 262, bit [63:0] P = '1);
  rand bit [15:0] a, b, c, d, e;
  rand bit [7:0] f, g, h, k, m;
  rand int n;
  rand bit [63:0] w;
  bit [7:0] ub = 255, x = 8'hff;
  bit [3:0] nib = 4'hf;
  byte sb = -1, s8 = -8;
  constraint sums { a == ub + 1; b == sb + 0 * b; c == 16'(x << 4); }
  constraint fills { d == '1; e == (ub * ub) / 2; }
  constraint operators {
    f == (nib ~^ 8'h33); g == $unsigned(s8); h == 8'(s8 >>> 2);
    n == $signed(nib) + $clog2(ub + 1); k == {2{nib}}; m == {nib, 1'b0, ^x};
  }
  constraint wide { w == P; }
endclass
class sv_constraint_dist #(int U = 262);
  rand bit [7:0] a;
  rand byte b;
  constraint c { a dist {U := 9, 6 := 1, [8:9] := 1}; }
  constraint d { b dist {253 := 9, -3 := 1}; }
endclass
typedef enum bit [2:0] {SV_CT_A = 1, SV_CT_B = 5} sv_constraint_enum;
class sv_constraint_closed;
  rand sv_constraint_enum e;
  rand bit [5:0] v;
  bit [5:0] t = 3;
  int state = 3;
  constraint is_state { v == 5; v == t; }
  constraint not_member { e == state; }
endclass
// 5.7.1: spaces around the base, capital bases and digits and a signed base
// denote the same number for every reader: constraint, bin and expression.
class sv_constraint_literal_forms;
  rand bit [69:0] d;
  rand bit [32:0] h;
  constraint c { d == 70'SD 8058745145738320874178; h inside {33 'Sh dACAda_c}; }
endclass
class sv_constraint_set;
  rand int x;
  constraint c { x inside {4, 6, 9}; }
endclass

// Constraints whose every pair of 16-bit values cannot be tried (18.5).
class sv_constraint_factors;
  rand bit [15:0] a, unrelated, b;
  constraint product { a * b == 32'd1200; }
endclass
class sv_constraint_impossible;
  rand bit [15:0] a, unrelated, b;
  constraint product { a * b == 32'd1200; }
  constraint limits { a < 30; b < 30; }
endclass
// A case equality is decided by its operands' values, not by a range that has
// one value while a variable has none yet (11.4.5).
class sv_constraint_identity;
  rand bit [7:0] a, b;
  constraint sum { a === ((b & 8'h0f) / 16) + 3; }
endclass
class sv_constraint_identity_product;
  rand bit [3:0] a, b;
  constraint product { (b * a) === (4'd0 - a); }
endclass
class sv_constraint_offset;
  rand bit [15:0] a;
  rand bit [14:0] b;
  constraint sum { (~b) + 32'd3946 * a == ~32'd77 + 32'd3946 * 32'd1234; }
endclass

// State properties of signed types, read by an inline constraint (6.11.3, 18.7).
class sv_constraint_signed_leaf;
  int far = -5;
endclass
class sv_constraint_signed_state;
  rand bit signed [3:0] b;
  rand int w;
  byte low = -3;
  const shortint fixed = -4;
  bit signed [4:0] bits = -6;
  bit [3:0] plain = 4'hd;
  sv_constraint_signed_leaf leaf;
  function new(); leaf = new; endfunction
  function int own(); return this.randomize() with { b == low; }; endfunction
endclass

module sv_constraint_operand_types;
  sv_constraint_types #() o;
  sv_constraint_dist #() q;
  sv_constraint_closed z;
  sv_constraint_set y;
  sv_constraint_literal_forms literal_forms;
  logic [32:0] literal_value;
  covergroup sv_literal_bins;
    coverpoint literal_value { bins spaced = {33 'Sh dACAda_c}; bins octal = {'so17}; }
  endgroup
  sv_literal_bins literal_bins;
  // A guard's operands take their common width and sign (11.6.1, 11.8.1).
  logic [7:0] guarded = 255;
  covergroup sv_literal_guards;
    option.per_instance = 1;
    below: coverpoint guarded iff (guarded < 'sh8000_0000) { bins b = {255}; }
    filled: coverpoint guarded iff (guarded == '1) { bins b = {255}; }
    unfilled: coverpoint guarded iff (guarded != '1) { bins b = {255}; }
    signed_literal: coverpoint guarded iff (guarded == 8'shFF) { bins b = {255}; }
    wrapped: coverpoint guarded iff (guarded + 8'd2 == 8'd1) { bins b = {255}; }
    shifted: coverpoint guarded iff (guarded >> 2'sb11 == 8'd31) { bins b = {255}; }
    squares: coverpoint guarded { bins b[] = {2000000000, 255} with (item * item > 100); }
    alone: coverpoint guarded { bins b = {255}; }
    product: cross alone, alone_too { ignore_bins i = product with (alone == '1 && alone_too == '1); }
    alone_too: coverpoint guarded { bins b = {255}; }
    halves: coverpoint guarded { bins low = {[0:9]}; bins high = {[10:255]}; }
    whole: coverpoint guarded { bins all = {[0:255]}; }
    sized: cross halves, whole { ignore_bins low = binsof(halves) intersect {8'd5}; }
  endgroup
  sv_literal_guards literal_guards;
  int ok, seen4, seen6, seen9, weight = 1;
  bit [15:0] a, c, d;
  bit [7:0] f, g, h, k, m, ub = 255, x = 8'hff;
  bit [3:0] nib = 4'hf;
  byte s8 = -8;
  logic [79:0] big = 80'h8000_0000_0000_0000_0003;
  bit [79:0] v80;
  bit r;
  sv_constraint_enum e;
  sv_constraint_signed_state state;
  sv_constraint_factors factors;
  sv_constraint_impossible impossible;
  sv_constraint_offset offset;
  sv_constraint_identity identical;
  sv_constraint_identity_product identical_product;
  bit [15:0] p, q16;
  int failures = 0;
  // A value range one of whose bounds is unknown (11.4.13): the known bound
  // decides where it excludes the value; one whose left bound is the greater
  // is empty.
  localparam logic [4:0] INSIDE_RANGES = {8'd5 inside {[8'hxx:8'd3]}, 8'd5 inside {[8'd6:8'hxx]},
      8'd5 inside {[8'd1:8'hxx]}, 8'd3 inside {[5:1]}, 8'd3 inside {[1:5]}};
`define CT(NAME, COND) if (!(COND)) begin failures++; $display("FAIL %s", NAME); end
  initial begin
    o = new; q = new; z = new; y = new;
    ok = o.randomize();
    `CT("class constraints with a solution", ok == 1)
    `CT("an operator keeps the carry of its context", o.a == 256)
    `CT("an operand in an unsigned comparison is extended with zeros", o.b == 255)
    `CT("a cast computes its operand in the cast's width", o.c == 16'h0ff0)
    `CT("'1 fills the width of the comparison", o.d == 16'hffff)
    `CT("a product keeps its high bits", o.e == 32512)
    `CT("~^", o.f == 8'hc3)
    `CT("$unsigned", o.g == 8'hf8)
    `CT(">>> of a signed value", o.h == 8'hfe)
    `CT("$signed and $clog2", o.n == 7)
    `CT("replication", o.k == 8'hff)
    `CT("concatenation and reduction", o.m == 8'h3c)
    `CT("a parameter of 64 one bits", o.w == '1)
    repeat (40) begin
      ok = q.randomize();
      `CT("a dist item the subject cannot equal weights nothing",
          ok == 1 && (q.a == 6 || q.a == 8 || q.a == 9) && q.b == -3)
    end
    z.not_member.constraint_mode(0);
    `CT("a state variable keeps its value", z.randomize() == 0)
    z.is_state.constraint_mode(0); z.not_member.constraint_mode(1);
    `CT("an enumeration takes its members only", z.randomize() == 0)
    repeat (300) begin
      ok = y.randomize();
      seen4 += y.x == 4; seen6 += y.x == 6; seen9 += y.x == 9;
    end
    `CT("the values of a set are equally likely",
        seen4 + seen6 + seen9 == 300 && seen4 > 60 && seen6 > 60 && seen9 > 60)
    // The calling scope's forms.
    ok = std::randomize(a, c, d) with {
      a == ub + 1; c == 16'(x << 4); d == '1; };
    `CT("std::randomize widths", ok == 1 && a == 256 && c == 16'h0ff0 && d == 16'hffff)
    ok = std::randomize(f, g, h, k, m) with {
      f == (nib ~^ 8'h33); g == $unsigned(s8); h == 8'(s8 >>> 2);
      k == {2{nib}}; m == {nib, 1'b0, ^x}; };
    `CT("std::randomize operators", ok == 1 && f == 8'hc3 && g == 8'hf8
        && h == 8'hfe && k == 8'hff && m == 8'h3c)
    ok = std::randomize(v80, r) with { v80 == big; r == (big >= 65'h1_0000_0000_0000_0000); };
    `CT("a value of the calling scope wider than 64 bits", ok == 1 && v80 == big && r)
    repeat (40) begin
      ok = std::randomize(f) with { f dist {262 := 9, 6 := weight + 1, 7 := 2 - 2}; };
      `CT("std::randomize dist", ok == 1 && f == 6)
    end
    ok = std::randomize(e) with { e == nib - 12; };
    `CT("std::randomize of an enumeration", ok == 0)
    y.c.constraint_mode(0);
    ok = y.randomize() with { x == $countones(big) + (|ub) - {1'b1, 2'(nib)}; };
    `CT("randomize with operators", ok == 1 && y.x == -3)
    state = new;
    ok = state.randomize() with { b == low; w == fixed; };
    `CT("a signed state property", ok == 1 && state.b == -3 && state.w == -4)
    ok = state.randomize() with { b == leaf.far; w == bits; };
    `CT("a signed property of a nested object", ok == 1 && state.b == -5 && state.w == -6)
    ok = state.randomize() with { w == state.low + 1; b < 0; };
    `CT("a signed property through a handle", ok == 1 && state.w == -2 && state.b < 0)
    ok = state.own();
    `CT("a signed property in a method", ok == 1 && state.b == -3)
    ok = state.randomize() with { w == plain; };
    `CT("an unsigned state property", ok == 1 && state.w == 13)
    ok = state.randomize(low) with { low == -100; };
    `CT("a listed state property keeps its sign", ok == 1 && state.low == -100)
    `CT("a value range with an unknown bound", INSIDE_RANGES === 5'b00x01)
    factors = new;
    impossible = new;
    offset = new;
    identical = new;
    identical_product = new;
    repeat (3) begin
      ok = factors.randomize();
      `CT("16-bit factors of a small product", ok == 1 && factors.a * factors.b == 32'd1200)
      ok = std::randomize(p, q16) with { p * q16 == 32'd1200; p > q16; };
      `CT("std::randomize of 16-bit factors", ok == 1 && p * q16 == 32'd1200 && p > q16)
      ok = identical.randomize();
      `CT("a case equality with a masked quotient", ok == 1 && identical.a == 3)
      ok = identical_product.randomize();
      `CT("a case equality with a product", ok == 1
          && 4'(identical_product.b * identical_product.a) === 4'(4'd0 - identical_product.a))
      ok = impossible.randomize();
      `CT("16-bit factors beyond their ranges", ok == 0)
      ok = offset.randomize();
      `CT("a complement and a product of 16-bit values", ok == 1
          && (~32'(offset.b)) + 32'd3946 * offset.a == ~32'd77 + 32'd3946 * 32'd1234)
    end
    literal_forms = new;
    ok = literal_forms.randomize();
    `CT("a wide signed decimal literal", ok == 1
        && literal_forms.d === 70'h34dd8e1cfcc02b0ac2)
    `CT("a spaced hexadecimal literal", literal_forms.h === 33'h0dacadac)
    literal_bins = new;
    literal_value = 33'h0dacadac;
    literal_bins.sample();
    `CT("a bin of a spaced hexadecimal literal", literal_bins.get_inst_coverage() == 50.0)
    literal_value = 33'd15;
    literal_bins.sample();
    `CT("a bin of an unsized signed octal literal", literal_bins.get_inst_coverage() == 100.0)
    `CT("an underscore after the base", 32'h_dead_beef === 32'hdeadbeef
        && 8'b_1010_0101 === 8'ha5 && 16'd_1_00 === 16'd100)
    literal_guards = new;
    literal_guards.sample();
    `CT("a guard with a signed literal of 32 bits", literal_guards.below.get_inst_coverage() == 100.0)
    `CT("a guard equal to '1", literal_guards.filled.get_inst_coverage() == 100.0)
    `CT("a guard not equal to '1", literal_guards.unfilled.get_inst_coverage() == 0.0)
    `CT("a guard with a signed literal", literal_guards.signed_literal.get_inst_coverage() == 100.0)
    `CT("a guard whose sum wraps", literal_guards.wrapped.get_inst_coverage() == 100.0)
    `CT("a guard shifting by a signed literal", literal_guards.shifted.get_inst_coverage() == 100.0)
    `CT("a bin array's values under a product", literal_guards.squares.get_inst_coverage() == 50.0)
    `CT("a cross filter with '1", literal_guards.product.get_inst_coverage() == 0.0)
    `CT("an intersect with a sized literal", literal_guards.sized.get_inst_coverage() == 100.0)
    if (failures == 0) $display("PASS");
  end
`undef CT
endmodule
