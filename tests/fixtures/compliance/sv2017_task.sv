// fsim: top=sv_task_copyout_signedness_batch56 top=sv_time_without_timescale top=sv_typed_patterns top=sv_typedef_nonintegral_cast_batch56 top=sv_unknown_arguments top=b58_unnamed_block_import top=sv_unpacked_conditionals top=upward_generated_scope_callable_top top=sv_wait_function_reads std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 9 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_task_copyout_signedness_batch56 ====
// IEEE 1800-2017 13.3.3: task copy-out assigns from the formal's type.
module sv_task_copyout_signedness_batch56;
  logic signed [15:0] signed_actual;
  logic [15:0] unsigned_actual;
  bit [15:0] two_state_actual;
  task unsigned_output(output logic [7:0] value);
    value = 8'h80;
  endtask
  task signed_output(output logic signed [7:0] value);
    value = -8'sd2;
  endtask
  task unknown_output(output logic signed [7:0] value);
    value = 8'bx0z00111;
  endtask
  task change_value(inout logic signed [7:0] value);
    value = -8'sd3;
  endtask
  initial begin
    unsigned_output(signed_actual);
    if (signed_actual !== 16'h0080) $fatal(1, "unsigned output sign extended");
    signed_output(unsigned_actual);
    if (unsigned_actual !== 16'hfffe) $fatal(1, "signed output zero extended");
    unknown_output(unsigned_actual);
    if (unsigned_actual !== 16'bxxxxxxxxx0z00111) $fatal(1, "signed X extension");
    unknown_output(two_state_actual);
    if (two_state_actual !== 16'h0007) $fatal(1, "two-state output conversion");
    change_value(unsigned_actual);
    if (unsigned_actual !== 16'hfffd) $fatal(1, "inout output extension");
    $display("PASS");
  end
endmodule


// ==== sv_time_without_timescale ====
// IEEE 1800-2017 20.3: $time, $stime and $realtime in a design unit without
// a timescale return time in the unit used by its delays.
module sv_time_without_timescale;
  int failures = 0;
  initial begin
    #10;
    if ($time != 10) failures++;
    if (!($time < 30)) failures++;
    while ($time < 30) #1;
    if ($time != 30) failures++;
    if ($stime != 30) failures++;
    if ($realtime != 30.0) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL failures=%0d", failures);
  end
endmodule


// ==== sv_typed_patterns ====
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


// ==== sv_typedef_nonintegral_cast_batch56 ====
// IEEE 1800-2017 6.24.1: typedef names preserve cast target semantics.
package cast_types;
  typedef string text_t;
  typedef real real_t;
  typedef shortreal short_t;
endpackage
module sv_typedef_nonintegral_cast_batch56;
  typedef cast_types::text_t text_alias;
  typedef cast_types::real_t real_alias;
  typedef logic [15:0] word_t;
  int calls;
  function automatic logic [15:0] letters();
    calls++;
    return "Hi";
  endfunction
  initial begin
    string text_value;
    real real_value;
    shortreal short_value;
    word_t packed_value;
    text_value = text_alias'(letters());
    if (text_value != "Hi" || calls != 1) $fatal(1, "string alias cast");
    text_value = cast_types::text_t'(text_value);
    if (text_value != "Hi") $fatal(1, "string identity cast");
    real_value = real_alias'(-123);
    if (real_value != -123.0) $fatal(1, "real alias cast");
    short_value = cast_types::short_t'(1.5);
    real_value = real_alias'(short_value);
    if (real_value != 1.5) $fatal(1, "real precision cast");
    packed_value = word_t'(real_value);
    if (packed_value != 2) $fatal(1, "integral cast rounds real");
    $display("PASS");
  end
endmodule


// ==== sv_unknown_arguments ====
// An argument of a two-state type takes 0 for the x and z bits of its actual: array sizes,
// characters, semaphore and mailbox counts and associative-array keys (IEEE 1800-2017 6.3.1,
// 6.16.2, 7.5.1, 7.8.6, 7.9.2, 15.3, 15.4, 18.13.2).
module sv_unknown_arguments;
  logic [2:0] x = 3'bx01;  // reads 1 where two-state
  logic [7:0] character = 8'b01x0_0001;  // reads "A"
  int failures = 0;
  int dynamic[];
  int by_int[int];
  int by_logic[logic [2:0]];
  string text = "abc";
  mailbox #(int) box;
  semaphore keys;
  int fd;

  class holder;
    int by_int[int];
    int dynamic[];
  endclass
  holder h = new;

  function automatic void check(logic [31:0] actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  initial begin
    dynamic = new[x];
    check(dynamic.size(), 1, "array size");
    dynamic[0] = 7;
    dynamic = new[x + 1](dynamic);
    check(dynamic.size(), 0, "size of an unknown sum");
    h.dynamic = new[x];
    check(h.dynamic.size(), 1, "size of a class property");
    text.putc(1, character);
    if (text != "aAc") begin
      failures++;
      $display("FAIL putc %s", text);
    end
    text[2] = character;
    text[0] = 8'hxx;
    if (text != "aAA") begin
      failures++;
      $display("FAIL characters %s", text);
    end
    text.realtoa(x);
    if (text.atoreal() != 1.0) begin
      failures++;
      $display("FAIL realtoa %s", text);
    end
    by_int[1] = 5;
    check(by_int.exists(x), 1, "exists, two-state key");
    by_int.delete(x);
    check(by_int.num(), 0, "delete, two-state key");
    by_logic[1] = 5;
    check(by_logic.exists(x), 0, "exists, four-state key");
    by_logic.delete(x);
    check(by_logic.num(), 1, "delete, four-state key");
    h.by_int[1] = 5;
    check(h.by_int.exists(x), 1, "exists, class property");
    h.by_int.delete(x);
    check(h.by_int.num(), 0, "delete, class property");
    check($urandom_range(x, x), 1, "random range");
    box = new(x);
    check(box.try_put(3), 1, "first message");
    check(box.try_put(4), 0, "second message");
    keys = new(x);
    check(keys.try_get(x), 1, "key taken");
    check(keys.try_get(), 0, "no key left");
    keys.put(x);
    check(keys.try_get(1), 1, "key returned");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_unnamed_block_import_batch58 ====
package b58_unnamed_block_import_pkg;
  localparam int imported_value = 11;
endpackage

package b58_if_block_import_pkg;
  localparam int if_imported_value = 13;
endpackage

package b58_loop_block_import_pkg;
  localparam int loop_imported_value = 17;
endpackage

module b58_unnamed_block_import;
  initial begin
    import b58_unnamed_block_import_pkg::*;
    if (imported_value != 11)
      $fatal(1, "unnamed initial-block import was lost");
    if (1) begin
      import b58_if_block_import_pkg::*;
      if (if_imported_value != 13)
        $fatal(1, "unnamed if-block import was lost");
    end
    repeat (1) begin
      import b58_loop_block_import_pkg::*;
      if (loop_imported_value != 17)
        $fatal(1, "unnamed loop-block import was lost");
    end
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_unpacked_conditionals ====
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


// ==== sv_upward_generated_scope_callable_batch58_20261013 ====
module upward_generated_scope_callable_child(output logic [3:0] value);
  initial begin
    value = '0;
    a.complete(value);
  end
endmodule

module upward_generated_scope_shadow_child(output logic [3:0] value);
  generate
    begin : a
      task automatic complete(output logic [3:0] result);
        result = 4'h3;
      endtask
    end
  endgenerate

  initial begin
    value = '0;
    a.complete(value);
  end
endmodule

module upward_generated_scope_parent #(parameter logic [3:0] TASK_VALUE = 4'h0) (
  output logic [3:0] parent_value,
  output logic [3:0] shadow_value);
  generate
    begin : a
      task automatic complete(output logic [3:0] result);
        result = TASK_VALUE;
      endtask
    end
  endgenerate

  upward_generated_scope_callable_child child(.value(parent_value));
  upward_generated_scope_shadow_child shadow(.value(shadow_value));
endmodule

module upward_generated_scope_callable_top;
  logic [3:0] left_parent_value;
  logic [3:0] right_parent_value;
  logic [3:0] left_shadow_value;
  logic [3:0] right_shadow_value;

  upward_generated_scope_parent #(.TASK_VALUE(4'hA)) left(
    .parent_value(left_parent_value),
    .shadow_value(left_shadow_value));
  upward_generated_scope_parent #(.TASK_VALUE(4'h5)) right(
    .parent_value(right_parent_value),
    .shadow_value(right_shadow_value));

  initial begin
    #1;
    if (left_parent_value !== 4'hA) begin
      $fatal(1, "left parent specialization supplied the wrong task value");
    end
    if (right_parent_value !== 4'h5) begin
      $fatal(1, "right parent specialization supplied the wrong task value");
    end
    if (left_shadow_value !== 4'h3 || right_shadow_value !== 4'h3) begin
      $fatal(1, "child-local generated scope did not shadow its parent");
    end
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_wait_function_reads ====
// A wait statement ends when its condition becomes true (IEEE 1800-2017 9.4.3), whatever made it so:
// also when a function the condition calls reads a variable, a string, a queue, an array element, a
// net, an object's member or a static property that no operand of the condition names.
module sv_wait_function_reads;
  class item;
    int count;
    static int total;
    function int get();
      return count;
    endfunction
  endclass

  item a = new;
  int number, queue[$], array[3];
  string text;
  logic [3:0] source;
  wire [3:0] net = source;
  int woken;
  time last;

  function automatic int read_number();
    return number;
  endfunction
  function automatic int through();
    return read_number() + 1;
  endfunction
  function automatic int read_queue();
    return queue.size();
  endfunction
  function automatic bit read_text(string expected);
    return text == expected;
  endfunction
  function automatic int read_element(int index);
    return array[index];
  endfunction
  function automatic logic [3:0] read_net();
    return net;
  endfunction
  function automatic int read_global();
    return a.count;
  endfunction
  function automatic int read_actual(item object);
    return object.get();
  endfunction
  function automatic int read_static();
    return item::total;
  endfunction

  task automatic expect_wake(int total, time when_woken);
    #1;
    if (woken != total || last != when_woken) begin
      $display("FAIL woken %0d of %0d, last %0t of %0t", woken, total, last, when_woken);
      $finish;
    end
  endtask
  task automatic wake();
    woken++;
    last = $time;
  endtask

  initial begin
    fork
      begin wait (read_number() == 1); wake(); end
      begin wait (through() == 3); wake(); end
      begin wait (read_queue() == 1); wake(); end
      begin wait (read_text("go")); wake(); end
      begin wait (read_element(2) == 5); wake(); end
      begin wait (read_net() == 6); wake(); end
      begin wait (read_global() == 7); wake(); end
      begin wait (read_actual(a) == 8); wake(); end
      begin wait (read_static() == 9); wake(); end
      begin wait (read_number() == 3 && read_text("end")); wake(); end
    join_none
    #1 number = 1;
    expect_wake(1, 1);
    number = 2;
    expect_wake(2, 2);
    queue.push_back(0);
    expect_wake(3, 3);
    text = "go";
    expect_wake(4, 4);
    array[2] = 5;
    expect_wake(5, 5);
    source = 6;
    expect_wake(6, 6);
    a.count = 7;
    expect_wake(7, 7);
    a.count = 8;
    expect_wake(8, 8);
    item::total = 9;
    expect_wake(9, 9);
    text = "end";
    expect_wake(9, 9);
    number = 3;
    expect_wake(10, 11);
    $display("PASS");
    $finish;
  end
endmodule
