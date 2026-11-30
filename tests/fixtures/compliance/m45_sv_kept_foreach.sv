// fsim: top=top std=2023
// SPDX-License-Identifier: Apache-2.0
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
class box #(type T = int, int N = 3);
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
module top;
  localparam int W = weighted();
  int failures;
  string seen;
  int down[1:0][0:2];
  int q[$][2];
  string names[2];
  int by_key[string][int];
  byte seen_bytes[$];
  initial begin
    static box #(byte, 2) narrow = new;
    static box #(int) wide = new;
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
