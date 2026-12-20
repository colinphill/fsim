// fsim: top=sv_aggregate_equality_operands std=2017
// SPDX-License-Identifier: Apache-2.0
// Unpacked structures compare whole, whichever operand is a variable, an
// element, a member, a class property or a function's result (IEEE 1800-2017
// 7.2, 11.2.2).
module sv_aggregate_equality_operands;
  typedef struct { int x; string s; } pair_t;
  typedef struct { pair_t in; int n; } outer_t;
  class holder;
    pair_t p;
    static pair_t sp;
    function pair_t get(); return p; endfunction
  endclass
  pair_t value, row[3], grid[2][3];
  pair_t queue[$];
  outer_t outer;
  int failures;
  function automatic pair_t make(int x, string s);
    pair_t result;
    result.x = x;
    result.s = s;
    return result;
  endfunction
  function automatic void check(string what, bit got, bit expected);
    if (got !== expected) begin
      $display("%s: got %0d, expected %0d", what, got, expected);
      failures++;
    end
  endfunction
  initial begin
    automatic holder h = new;
    value = make(3, "a");
    check("element unequal", value == row[1], 0);
    row[1] = value;
    check("element", value == row[1], 1);
    check("element first", row[1] != value, 0);
    grid[1][2] = value;
    check("two dimensions", grid[1][2] == value, 1);
    queue.push_back(value);
    check("queue", value == queue[0], 1);
    outer.in = value;
    check("member", outer.in == value, 1);
    check("property unequal", h.p == value, 0);
    h.p = value;
    holder::sp = value;
    check("property", value == h.p, 1);
    check("static property", holder::sp != value, 0);
    check("function", make(3, "a") == value, 1);
    check("function unequal", value == make(3, "b"), 0);
    check("method", value == h.get(), 1);
    if (failures == 0) $display("PASS");
    else $fatal(1, "%0d failures", failures);
  end
endmodule
