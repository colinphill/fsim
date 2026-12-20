// fsim: top=sv_typed_patterns std=2017
// SPDX-License-Identifier: Apache-2.0
// An assignment pattern has the type it names, or the one the assignment, formal or function
// result it is written for gives it, also as a conditional expression's operand; as an operand
// it has that type's width (IEEE 1800-2017 10.9, 11.4.11, 13.5).
module sv_typed_patterns;
  typedef struct packed { int a; logic [7:0] l; } p;
  typedef logic [1:0][7:0] bytes_t;
  typedef struct { int a; p b; } u;
  class holder;
    p value;
    function automatic logic [39:0] same(p x); return x; endfunction
  endclass
  int one = 1;
  bit yes = 1;
  p v;
  logic [79:0] big;
  u record;
  u records[2];
  p values[2];
  p list[];
  int index = 1;
  holder h = new;
  logic [39:0] net;
  int failures = 0;

  assign net = p'{one, 2};

  task check(logic [79:0] actual, logic [79:0] expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %h, expected %h", what, actual, expected);
    end
  endtask
  task by_value(p x, logic [39:0] expected); check(x, expected, "task formal"); endtask
  function automatic logic [39:0] same(p x); return x; endfunction
  function automatic p choose(bit c); return c ? '{one, 2} : '{l: 3, a: 4}; endfunction

  initial begin
    string s;
    s = $sformatf("%h", p'{one, 2});
    if (s != "0000000102") begin
      failures++;
      $display("FAIL text %s", s);
    end
    if ($bits(p'{one, 2}) != 40) failures++;
    big = p'{one, 2};
    check(big, 80'h102, "wider target");
    big <= p'{one + 1, 2};
    #1 check(big, 80'h202, "nonblocking");
    big = {p'{one, 2}, 4'd1};
    check(big, 80'h1021, "concatenation");
    v = yes ? '{one, 2} : '{3, 4};
    check(v, 40'h102, "conditional");
    v = !yes ? '{one, 2} : yes ? '{l: 3, a: 4} : '{default: 5};
    check(v, 40'h403, "nested conditional");
    v = yes ? p'{one, 2} : p'{3, 4};
    check(v, 40'h102, "conditional of typed patterns");
    by_value('{one, 2}, 40'h102);
    by_value(p'{one, 2}, 40'h102);
    by_value(yes ? '{one, 2} : '{3, 4}, 40'h102);
    check(same('{one, 2}), 40'h102, "function formal");
    check(same('{default: 3}), 40'h303, "default");
    check(h.same('{one, 2}), 40'h102, "method formal");
    h.value = yes ? '{one, 2} : '{3, 4};
    check(h.value, 40'h102, "property");
    check(choose(1), 40'h102, "result");
    check(choose(0), 40'h403, "other result");
    check(bytes_t'{one, 2}, 16'h0102, "packed array");
    check(bytes_t'{default: 3}, 16'h0303, "packed array default");
    record.b = yes ? '{one, 2} : '{3, 4};
    check(record.b, 40'h102, "member");
    record.b = '{one + 2, 4};
    check(record.b, 40'h304, "pattern in a member");
    records[index].b = yes ? '{one, 2} : '{3, 4};
    check(records[1].b, 40'h102, "member of an element");
    records[0].b = '{one, 2};
    check(records[0].b, 40'h102, "pattern in a member of an element");
    values[index] = yes ? '{one, 2} : '{3, 4};
    check(values[1], 40'h102, "element");
    values[0] = !yes ? '{one, 2} : '{3, 4};
    check(values[0], 40'h304, "element at a constant index");
    list = new[2];
    list[index] = yes ? '{one, 2} : '{3, 4};
    check(list[1], 40'h102, "dynamic array element");
    check(v == p'{l: 2, a: 1}, 1, "comparison");
    check(net, 40'h102, "net");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
