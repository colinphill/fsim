// fsim: top=sv_intra_assignment_event_values std=2017
// SPDX-License-Identifier: Apache-2.0
// An intra-assignment event control waits after the right-hand side is evaluated, whatever the
// target is (IEEE 1800-2017 9.4.5: `a = @(posedge clk) b` is `temp = b; @(posedge clk) a = temp`).
module sv_intra_assignment_event_values;
  typedef struct packed { logic [7:0] a; logic [7:0] b; } p;
  typedef struct { int a; p b; string s; } u;
  class item;
    int count;
    static int shared;
    string text;
    int list[2];
    item next;
  endclass
  int x;
  string t;
  real r;
  logic clk = 0;
  event ev;
  int whole, repeated, by_event, expression, called, calls, elements[3], queue[$], dynamic[], map[string];
  int two[2][2], array_source[3], array_target[3], automatic_result, held_local;
  logic [15:0] part;
  p record;
  u unpacked, records[2], unpacked_source, unpacked_target;
  string text, texts[2];
  real ratio;
  int from_real;
  item object = new, other = new, handle;
  wire clock = clk;
  int failures = 0;

  function automatic int next_value();
    calls++;
    return x;
  endfunction

  function automatic void check(int actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  task automatic wait_in_task(output int result);
    int local_value = 100;
    fork
      #2 local_value = 7;
    join_none
    result = @(posedge clk) local_value + x;
  endtask

  initial begin
    x = 100;
    t = "early";
    r = 1.5;
    dynamic = new[2];
    array_source = '{1, 2, 3};
    unpacked_source.a = 100;
    other.count = 100;
    object.next = other;
    fork
      whole = @(posedge clk) x;
      repeated = repeat (2) @(clk) x;
      by_event = @ev x;
      expression = @(posedge clk) x + 1;
      called = @(posedge clk) next_value();
      elements[1] = @(posedge clk) x;
      queue[0] = @(posedge clk) x;
      dynamic[1] = @(posedge clk) x;
      map["k"] = @(posedge clk) x;
      two[1][0] = @(posedge clk) x;
      array_target = @(posedge clk) array_source;
      part[11:4] = @(posedge clk) x;
      record.b = @(posedge clk) x;
      unpacked.a = @(posedge clk) x;
      unpacked.b.a = @(posedge clk) x;
      unpacked.s = @(posedge clk) t;
      records[1].a = @(posedge clk) x;
      unpacked_target = @(posedge clk) unpacked_source;
      text = @(posedge clk) t;
      texts[1] = @(posedge clk) t;
      ratio = @(posedge clk) r;
      from_real = @(posedge clk) r;
      object.count = @(posedge clk) x;
      object.text = @(posedge clk) t;
      object.list[1] = @(posedge clk) x;
      object.next.next = @(posedge clk) object;
      item::shared = @(posedge clk) x;
      handle = @(posedge clk) other;
      wait_in_task(automatic_result);
    join_none
    #1;
    queue.push_back(0);
    x = 103;
    t = "late";
    r = 9.0;
    array_source = '{4, 5, 6};
    unpacked_source.a = 103;
    other.count = 103;
    #4 clk = 1;
    -> ev;
    #1 x = 5;
    clk = 0;
    #1;
    check(whole, 100, "variable");
    check(repeated, 100, "repeat");
    check(by_event, 100, "named event");
    check(expression, 101, "expression");
    check(called, 100, "function result");
    check(calls, 1, "function calls");
    check(elements[1], 100, "array element");
    check(queue[0], 100, "queue element");
    check(dynamic[1], 100, "dynamic array element");
    check(map["k"], 100, "associative array element");
    check(two[1][0], 100, "element of two dimensions");
    check(array_target[2], 3, "whole array");
    check(part[11:4], 100, "part select");
    check(record.b, 100, "packed member");
    check(unpacked.a, 100, "unpacked member");
    check(unpacked.b.a, 100, "packed member of an unpacked member");
    check(unpacked.s == "early", 1, "string member");
    check(records[1].a, 100, "member of an element");
    check(unpacked_target.a, 100, "whole structure");
    check(text == "early", 1, "string");
    check(texts[1] == "early", 1, "string element");
    check(ratio == 1.5, 1, "real");
    check(from_real, 2, "integer from a real");
    check(object.count, 100, "property");
    check(object.text == "early", 1, "string property");
    check(object.list[1], 100, "element of an array property");
    check(other.next == object, 1, "handle property");
    check(item::shared, 100, "static property");
    check(handle == other, 1, "handle");
    check(automatic_result, 200, "automatic variable");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
