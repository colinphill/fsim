// fsim: top=bf_sv_string_element_methods std=2023
// SPDX-License-Identifier: Apache-2.0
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
