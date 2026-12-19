// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.16, 7.4.2, 7.4.6, 7.6, 10.9.1, 10.4.2: fixed-size
// unpacked arrays of strings of a module, which the kernel holds as its own
// storage: element writes of two processes, nonblocking element writes,
// descending and multidimensional arrays, whole-array copies, comparisons
// and arguments, assignment patterns, and indexes outside the bounds, which
// read "" and write nothing.
module fixed_string_arrays;
  string a[4];
  string d[3:1];
  string m[2][3];
  string q[4];
  string untouched[4];
  int k;
  logic clk = 0;
  int errors = 0;

  always #5 clk = ~clk;
  always @(posedge clk) begin
    a[k % 4] = $sformatf("a%0d", k);
    a[(k + 1) % 4] = {a[k % 4], "x"};
    d[1 + k % 3] = a[k % 4];
    m[k % 2][k % 3] = {d[1 + k % 3], "-", a[0]};
    k++;
  end
  always @(posedge clk) q[k % 4] <= $sformatf("nb%0d", k % 4);

  function automatic int total(string s[4]);
    total = 0;
    foreach (s[i]) total += s[i].len();
  endfunction

  task automatic check(string what, string got, string want);
    if (got != want) begin
      errors++;
      $display("FAIL %s: got [%s] want [%s]", what, got, want);
    end
  endtask

  // Outside the bounds, many times and with other strings alive, in a
  // process of its own, which the kernel compiles whole.
  string held[4];
  string seen = "";
  string last = "";
  initial begin
    int n;
    held[0] = "zero";
    held[3] = "three";
    #1;
    for (int i = 0; i < 200; i++) begin
      n = (i % 2 == 0) ? 4 + i : -1 - i;
      last = held[n];
      seen = {seen, last, held[n], untouched[n]};
      held[n] = "lost";
    end
    seen = {seen, "|", held[0], held[1], held[2], held[3]};
    $display("outside [%s] [%s] [%s]", held[n], last, seen);
  end

  initial begin
    string c[4];
    int n;
    repeat (7) @(negedge clk);
    check("a0", a[0], "a4");
    check("a1", a[1], "a5");
    check("a2", a[2], "a6");
    check("a3", a[3], "a6x");
    check("d3", d[3], "a5");
    check("d2", d[2], "a4");
    check("d1", d[1], "a6");
    check("m00", m[0][0], "a6-a4");
    check("m01", m[0][1], "a4-a4");
    check("m02", m[0][2], "a2-a0");
    check("m10", m[1][0], "a3-a3x");
    check("m11", m[1][1], "a1-a0");
    check("m12", m[1][2], "a5-a4");
    foreach (q[i]) check("q", q[i], $sformatf("nb%0d", i));
    if (total(a) != 9) begin errors++; $display("FAIL total %0d", total(a)); end
    c = a;
    if (!(c == a)) begin errors++; $display("FAIL equal"); end
    c[2] = "other";
    if (c == a) begin errors++; $display("FAIL differs"); end
    // Outside the bounds, many times and with other strings alive.
    for (int i = 0; i < 200; i++) begin
      n = (i % 2 == 0) ? 4 + i : -1 - i;
      check("read outside", a[n], "");
      check("read outside untouched", untouched[n], "");
      check("concat outside", {"<", a[n], ">", a[2]}, "<>a6");
      a[n] = $sformatf("lost%0d", i);
    end
    check("outside seen", seen, "|zerothree");
    check("outside last", last, "");
    check("a0 kept", a[0], "a4");
    check("a3 kept", a[3], "a6x");
    check("untouched", untouched[0], "");
    a = '{"q", "w", "", "r"};
    check("pattern 1", a[1], "w");
    if (total(a) != 3) begin errors++; $display("FAIL pattern total"); end
    a = '{default: "dd"};
    check("default 3", a[3], "dd");
    if (errors == 0) $display("PASS");
    $finish;
  end
endmodule
