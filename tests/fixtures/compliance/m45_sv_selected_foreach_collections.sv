// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 12.7.3, 7.8, 7.9.4, 7.9.5, 20.7: a foreach over a collection
// selected through a class handle (`from.pred`, `h.m`) iterates it by its
// type: an associative dimension with first()/next() and a loop variable of
// its index type (a class handle, a string through a typedef), any other
// dimension from $left to $right (F-K-SV35/SV41: the parser took every
// selected collection for a bounded one: SVQUERY-003 and HIR-001 'k.id').
// Values verified on Vivado xsim 2025.2.1.
class node;
  int id;
  bit succ[node];
  bit pred[node];
  function new(int i); id = i; endfunction
  function void link(node from);
    pred = from.pred;
    foreach (from.pred[p]) p.succ[this] = 1;
  endfunction
endclass
typedef int by_name_t[string];
class holder;
  int m[node];
  by_name_t names;
  int grid[2][string];
  int q[$];
  int fixed[3:1];
  int none[];
endclass
module top;
  int failures;
  string seen;
  initial begin
    static node a = new(1), b = new(2), c = new(3);
    static holder h = new;
    b.pred[a] = 1;
    c.link(b);
    if (c.pred.num() != 1 || a.succ.num() != 1) failures++;
    h.m[a] = 5; h.m[c] = 6;
    h.names["p"] = 1; h.names["r"] = 2; h.names["t"] = 3;
    h.grid[0]["x"] = 7; h.grid[1]["y"] = 8;
    h.q = '{4, 5};
    h.fixed = '{30, 20, 10};
    foreach (h.m[k]) seen = {seen, $sformatf("m%0d=%0d ", k.id, h.m[k])};
    foreach (h.names[s]) begin
      if (s == "p") continue;
      if (s == "t") break;
      seen = {seen, "n", s, "=", $sformatf("%0d ", h.names[s])};
    end
    foreach (h.grid[i, s])
      seen = {seen, $sformatf("g%0d", i), s, $sformatf("=%0d ", h.grid[i][s])};
    foreach (h.q[i]) seen = {seen, $sformatf("q%0d=%0d ", i, h.q[i])};
    foreach (h.fixed[i]) seen = {seen, $sformatf("f%0d=%0d ", i, h.fixed[i])};
    foreach (h.none[i]) seen = {seen, "none "};
    if (seen != "m1=5 m3=6 nr=2 g0x=7 g1y=8 q0=4 q1=5 f3=30 f2=20 f1=10 ")
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d seen '%s'", failures, seen);
  end
endmodule
