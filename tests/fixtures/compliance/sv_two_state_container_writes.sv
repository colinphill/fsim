// fsim: top=sv_two_state_container_writes std=2017
// SPDX-License-Identifier: Apache-2.0
// A four-state value stored in a two-state element of an unpacked array, queue, dynamic or
// associative array, structure or class property takes 0 for its x and z bits (IEEE 1800-2017
// 6.3.1, 6.22.2, 10.9).
module sv_two_state_container_writes;
  typedef struct { int a; logic [3:0] l; } pair_t;
  typedef struct packed { bit [7:0] a; logic [3:0] l; } packed_t;
  class holder;
    int a;
    int q[$];
  endclass
  logic [7:0] d = 8'b1x0z_0x11;  // reads 8'b1000_0011 = 131 where two-state
  logic [7:0] dq[$];
  int failures = 0;

  int q[$];
  int dyn[];
  int assoc[int];
  int named[string];
  bit [7:0] fixed[0:1];
  bit [7:0] grid[0:1][0:1];
  int nested[$][$];
  int later[0:1];
  pair_t pairs[$];
  pair_t one;
  packed_t packs[$];
  bit [7:0] bytes[$];
  holder h = new;

  function automatic void check(int actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction
  function automatic int first(int values[$]);
    return values[0];
  endfunction

  initial begin
    dq.push_back(d);
    q.push_back(d);
    q.push_front(d);
    q.insert(1, d);
    check(q.sum(), 393, "push");
    q[0] = 0;
    q[0] = d;
    check(q[0], 131, "queue element");
    q[1] += d;
    check(q[1], 0, "compound");
    q = {d, 5};
    check(q[0], 131, "concatenation");
    q = '{d, 5};
    check(q[0], 131, "pattern");
    foreach (dq[i]) q.push_back(dq[i]);
    check(q[2], 131, "element of a four-state queue");
    void'($cast(q[0], d));
    check(q[0], 131, "cast");
    dyn = new[2];
    dyn[1] = d;
    check(dyn[1], 131, "dynamic array");
    dyn = '{2{d}};
    check(dyn[0] + dyn[1], 262, "replicated pattern");
    assoc[3] = d;
    check(assoc[3], 131, "associative array");
    assoc = '{3: d, default: d};
    check(assoc[3] + assoc[9], 262, "associative pattern");
    named["a"] = d;
    check(named["a"], 131, "string key");
    fixed[1] = d;
    check(fixed[1], 131, "fixed array");
    fixed = '{default: d};
    check(fixed[0], 131, "default pattern");
    fixed[0][6:3] = d[6:3];
    check(fixed[0], 8'b1000_0011, "part");
    for (int i = 4; i < 5; i++) fixed[1][i+:2] = d[6:5];
    check(fixed[1], 8'b1000_0011, "indexed part");
    grid[1][0] = d;
    check(grid[1][0], 131, "two dimensions");
    nested.push_back('{1});
    nested[0].push_back(d);
    nested[0][0] = d;
    check(nested[0][0] + nested[0][1], 262, "nested queue");
    one.a = d;
    pairs.push_back(one);
    pairs.push_back('{d, d});
    pairs[0].a = 0;
    pairs[0].a = d;
    check(pairs[0].a + pairs[1].a, 262, "structure member");
    if (pairs[1].l !== 4'b0x11) begin
      failures++;
      $display("FAIL four-state member %b", pairs[1].l);
    end
    packs.push_back('{d, d});
    if (packs[0] !== 12'b1000_0011_0x11) begin
      failures++;
      $display("FAIL packed pattern %b", packs[0]);
    end
    bytes.push_back(d);
    bytes[0][2] = d[2];
    bytes[0][7:4] = d[7:4];
    check(bytes[0], 131, "packed element parts");
    h.a = d;
    h.q.push_back(d);
    h.q[0] = d;
    check(h.a + h.q[0], 262, "class properties");
    check(first('{d}), 131, "argument");
    later[0] <= d;
    later[1] <= #2 d;
    #3;
    check(later[0] + later[1], 262, "nonblocking");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
