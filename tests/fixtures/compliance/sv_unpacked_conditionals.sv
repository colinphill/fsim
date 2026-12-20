// fsim: top=sv_unpacked_conditionals std=2017
// SPDX-License-Identifier: Apache-2.0
// The alternatives of a conditional expression assigned to an unpacked
// structure, array or queue may be assignment patterns, which take the
// target's type; only the chosen one is evaluated (IEEE 1800-2017 10.9,
// 11.4.11).
module sv_unpacked_conditionals;
  typedef struct { int a; string s; logic [3:0] v; } record_t;
  record_t whole, other = '{3, "b", 4};
  record_t list[2];
  int values[2];
  int queue[$], short_queue[$] = '{3};
  int dynamic[];
  bit yes = 1;
  int index = 1;
  int calls = 0;
  int failures = 0;

  function automatic int count(int value);
    calls++;
    return value;
  endfunction

  function automatic void check(int actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  initial begin
    whole = yes ? '{count(1), "a", 2} : '{count(5), "c", 6};
    check(whole.a, 1, "structure");
    check(whole.s == "a", 1, "string member");
    check(calls, 1, "evaluated alternatives");
    whole = !yes ? '{1, "a", 2} : other;
    check(whole.a, 3, "structure variable");
    check(whole.v, 4, "vector member");
    list[index] = yes ? '{a: 7, s: "x", v: 8} : '{default: 0, s: "y"};
    check(list[1].a, 7, "element");
    list[0] = yes ? list[1] : '{1, "a", 2};
    check(list[0].v, 8, "element by a constant index");
    values = yes ? '{4, 5} : '{6, 7};
    check(values[1], 5, "array");
    queue = yes ? '{4, 5, 6} : short_queue;
    check(queue.size(), 3, "queue");
    queue = !yes ? '{4, 5, 6} : short_queue;
    check(queue.size(), 1, "queue variable");
    dynamic = yes ? '{1, 2} : '{3};
    check(dynamic[1], 2, "dynamic array");
    if (failures == 0) $display("PASS");
  end
endmodule
