// fsim: top=bf_sv_string_method_argument_effects std=2023
// SPDX-License-Identifier: Apache-2.0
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
