// fsim: top=bf_sv_string_change_events top=bf_sv_string_element_events top=bf_sv_string_element_methods top=bf_sv_string_element_port_actuals top=bf_sv_string_event_chain top=bf_sv_string_method_argument_effects std=2023
// SPDX-License-Identifier: Apache-2.0
// Topic file: 6 self-checking designs, each run as its own top (run_compliance.cmake).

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
