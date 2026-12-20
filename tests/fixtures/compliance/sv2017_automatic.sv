// fsim: top=sv_aggregate_array_rows top=sv_aggregate_equality_operands top=sv_array_equality_bounds top=sv_array_method_locator_actual top=sv_array_method_locator_expressions top=sv_array_method_ordering_types top=sv_assertion_action_block_locals top=bf_sv_associative_front_erase top=sv_automatic_fork_activation_lifetime_batch59 top=sv_automatic_fork_frame_batch59 top=sv_automatic_fork_join_reuse_batch96 top=sv_automatic_fork_mailbox_wake_batch59 top=sv_automatic_fork_typed_context_controls_batch59 top=be_f_be16_17_interface_actuals top=b58_bits_anonymous_packed_struct top=b59_block_imported_typedef_visibility top=sv_block_typedef_patterns top=b58_block_import_event_shadow top=sv_blocks_run_on_own_events_only top=sv_bounded_queue_function_conversion std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_aggregate_array_rows ====
// Elements and rows of arrays of unpacked structures and strings with more
// than one dimension (IEEE 1800-2017 7.4.5, 7.6, 10.9.1, 10.4.2).
module sv_aggregate_array_rows;
  typedef struct { int x; int y; } pair_t;
  typedef struct { int n; string s; pair_t in; int arr[2]; } record_t;
  pair_t grid[2][3], copy[2][3], cube[2][2][2];
  pair_t row[3];
  pair_t down[2:0];
  record_t records[2][3], record_row[3];
  string names[2][2], name_row[2];
  int numbers[2][3], number_row[3];
  int i = 1, j = 2, failures;
  function automatic void check(string what, int got, int expected);
    if (got != expected) begin
      $display("%s: got %0d, expected %0d", what, got, expected);
      failures++;
    end
  endfunction
  function automatic int total(pair_t r[3]);
    return r[0].x + 10 * r[1].x + 100 * r[2].x;
  endfunction
  initial begin
    // One element takes a pattern.
    grid[i][j] = '{3, 4};
    check("pattern", grid[1][2].y, 4);
    check("other element", grid[0][2].y, 0);
    records[1][2] = '{1, "z", '{2, 3}, '{4, 5}};
    check("nested pattern", records[1][2].in.y + records[1][2].arr[1], 8);
    check("string member", records[1][2].s == "z", 1);
    cube[1][0][1] = '{5, 6};
    cube[0][1][1] = cube[1][0][1];
    check("three dimensions", cube[0][1][1].y, 6);
    // A whole row.
    row[0].x = 1; row[1].x = 2; row[2].x = 3;
    grid[0] = row;
    check("row written", grid[0][1].x, 2);
    check("row kept", grid[1][2].y, 4);
    row = grid[1];
    check("row read", row[2].y, 4);
    check("row read first", row[0].x, 0);
    copy[i] = grid[0];
    check("row to row", total(copy[1]), 321);
    check("row actual", total(grid[0]), 321);
    down = grid[0];
    check("other bounds", down[2].x + 10 * down[0].x, 31);
    grid[1] = '{'{7, 1}, '{8, 2}, '{9, 3}};
    check("row pattern", total(grid[1]), 987);
    record_row = records[1];
    check("record row", record_row[2].arr[0], 4);
    records[0] = record_row;
    check("record row string", records[0][2].s == "z", 1);
    names[1] = '{"a", "b"};
    name_row = names[1];
    names[0] = name_row;
    check("strings", names[0][1] == "b" && name_row[0] == "a", 1);
    // In the nonblocking region.
    copy[0] <= grid[1];
    copy[1] <= '{'{1, 1}, '{1, 1}, '{2, 1}};
    names[1] <= '{"c", "d"};
    records[1] <= record_row;
    numbers[i] <= '{4, 5, 6};
    check("before", total(copy[0]), 0);
    #1;
    number_row <= numbers[1];
    check("nonblocking row", total(copy[0]), 987);
    check("nonblocking pattern", total(copy[1]), 211);
    check("nonblocking strings", names[1][0] == "c" && names[1][1] == "d", 1);
    check("nonblocking numbers", numbers[1][2], 6);
    #1;
    check("nonblocking number row", number_row[0] + number_row[2], 10);
    if (failures == 0) $display("PASS");
    else $fatal(1, "%0d failures", failures);
  end
endmodule


// ==== sv_aggregate_equality_operands ====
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


// ==== sv_array_equality_bounds_20261013 ====
// IEEE 1800-2017 6.22.2(d), 11.2.2: fixed-array bounds may differ.
module sv_array_equality_bounds;
  logic [3:0] left_values[2:0];
  logic [3:0] right_values[5:7];
  logic [3:0] matrix_left[1:0][0:2];
  logic [3:0] matrix_right[4:5][9:7];
  initial begin
    left_values[2] = 1;
    left_values[1] = 2;
    left_values[0] = 3;
    right_values[5] = 1;
    right_values[6] = 2;
    right_values[7] = 3;
    if (!(left_values == right_values) || left_values !== right_values)
      $fatal(1, "equal arrays with different bounds or directions differ");
    left_values[2] = 4'bx001;
    right_values[5] = 4'bx001;
    if ((left_values == right_values) !== 1'bx || !(left_values === right_values))
      $fatal(1, "four-state equality changed with array bounds");
    right_values[7] = 4;
    if ((left_values == right_values) !== 1'b0 || !(left_values !== right_values))
      $fatal(1, "known mismatch did not dominate unknown elements");
    for (int row = 0; row < 2; ++row) begin
      for (int column = 0; column < 3; ++column) begin
        matrix_left[1-row][column] = row*3+column;
        matrix_right[4+row][9-column] = row*3+column;
      end
    end
    if (!(matrix_left == matrix_right))
      $fatal(1, "multidimensional comparison did not follow declaration order");
    matrix_right[5][7] = 15;
    if (!(matrix_left != matrix_right))
      $fatal(1, "multidimensional mismatch lost");
    $display("PASS");
  end
endmodule


// ==== sv_array_method_locator_actual ====
// IEEE 1800-2023 7.12.1, 13.5: a locator method returns a queue, which is
// passed as an actual argument for a queue formal.
module sv_array_method_locator_actual;
  int failures;

  task automatic check_queue(input string what, input int x[$], input int n, input int first);
    if (x.size() != n || (n > 0 && x[0] != first)) begin
      $display("FAIL %s: size %0d first %0d want size %0d first %0d",
               what, x.size(), n > 0 ? x[0] : -1, n, first);
      failures++;
    end
  endtask

  task automatic run();
    int q[$] = '{5, 3, 9, 6, 1};
    check_queue("min", q.min(), 1, 1);
    check_queue("max", q.max(), 1, 9);
    check_queue("find", q.find with (item > 4), 3, 5);
    check_queue("find_index", q.find_index with (item > 4), 3, 0);
    check_queue("min with", q.min() with (item % 4), 1, 5);
    check_queue("none", q.find with (item > 100), 0, 0);
  endtask

  initial begin
    run();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_array_method_locator_expressions ====
// IEEE 1800-2023 7.12.1: min, max, unique and unique_index take any
// expression of the iterator as their with clause (arithmetic, negation,
// remainder) and compare string and real elements, or the values of the
// expression, with their relational operators. min and max keep the first of
// equal values; unique keeps the first element of each distinct value.
module sv_array_method_locator_expressions;
  int failures;

  task automatic check_int(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic check_str(input string what, input string got, input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\" want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  task automatic check_real(input string what, input real got, input real want);
    if (got != want) begin
      $display("FAIL %s: got %f want %f", what, got, want);
      failures++;
    end
  endtask

  task automatic integers();
    int q[$] = '{5, 3, 9, 6, 1};
    int r[$];
    int idx[$];
    // Keys of item % 4: 1 3 1 2 1.
    r = q.min() with (item % 4);
    check_int("min rem size", r.size(), 1);
    check_int("min rem", r[0], 5);
    r = q.max() with (item % 4);
    check_int("max rem size", r.size(), 1);
    check_int("max rem", r[0], 3);
    // Keys of -item: -5 -3 -9 -6 -1.
    r = q.min() with (-item);
    check_int("min neg", r[0], 9);
    r = q.max() with (-item);
    check_int("max neg", r[0], 1);
    // Keys of item % 3: 2 0 0 0 1.
    r = q.unique() with (item % 3);
    check_int("unique size", r.size(), 3);
    check_int("unique 0", r[0], 5);
    check_int("unique 1", r[1], 3);
    check_int("unique 2", r[2], 1);
    idx = q.unique_index() with (item % 3);
    check_int("unique_index size", idx.size(), 3);
    check_int("unique_index 0", idx[0], 0);
    check_int("unique_index 1", idx[1], 1);
    check_int("unique_index 2", idx[2], 4);
    q.delete();
    r = q.min() with (item % 4);
    check_int("empty min", r.size(), 0);
    r = q.unique() with (item % 4);
    check_int("empty unique", r.size(), 0);
  endtask

  task automatic strings();
    string s[$] = '{"b", "c", "a", "b"};
    string w[$] = '{"ccc", "a", "bb", "dd"};
    string r[$];
    int idx[$];
    r = s.min();
    check_int("smin size", r.size(), 1);
    check_str("smin", r[0], "a");
    r = s.max();
    check_str("smax", r[0], "c");
    r = s.unique();
    check_int("sunique size", r.size(), 3);
    check_str("sunique 0", r[0], "b");
    check_str("sunique 1", r[1], "c");
    check_str("sunique 2", r[2], "a");
    idx = s.unique_index();
    check_int("sunique_index size", idx.size(), 3);
    check_int("sunique_index 2", idx[2], 2);
    // Lengths of w: 3 1 2 2.
    r = w.min() with (item.len());
    check_str("smin len", r[0], "a");
    r = w.max() with (item.len());
    check_str("smax len", r[0], "ccc");
    r = w.unique() with (item.len());
    check_int("sunique len size", r.size(), 3);
    check_str("sunique len 2", r[2], "bb");
  endtask

  task automatic reals();
    real q[$] = '{2.5, -1.5, 3.5, -1.5};
    real r[$];
    int idx[$];
    // Squares: 6.25 2.25 12.25 2.25.
    r = q.min() with (item * item);
    check_int("rmin size", r.size(), 1);
    check_real("rmin", r[0], -1.5);
    r = q.max() with (item * item);
    check_real("rmax", r[0], 3.5);
    r = q.unique() with (item * item);
    check_int("runique size", r.size(), 3);
    check_real("runique 1", r[1], -1.5);
    idx = q.unique_index() with (item * item);
    check_int("runique_index 2", idx[2], 2);
  endtask

  initial begin
    integers();
    strings();
    reals();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_array_method_ordering_types ====
// IEEE 1800-2023 7.12.2: reverse takes elements of any type, and sort and
// rsort order string and real elements, and order by any with expression of
// the iterator, with the relational operators of the element or key type.
module sv_array_method_ordering_types;
  int failures;

  task automatic check_str(input string what, input string got, input string want);
    if (got != want) begin
      $display("FAIL %s: got \"%s\" want \"%s\"", what, got, want);
      failures++;
    end
  endtask

  task automatic check_real(input string what, input real got, input real want);
    if (got != want) begin
      $display("FAIL %s: got %f want %f", what, got, want);
      failures++;
    end
  endtask

  task automatic check_int(input string what, input longint got, input longint want);
    if (got != want) begin
      $display("FAIL %s: got %0d want %0d", what, got, want);
      failures++;
    end
  endtask

  task automatic strings();
    string s[$] = '{"b", "c", "a", "b"};
    string w[$] = '{"ccc", "a", "bb", "dd"};
    string x[$] = '{"x", "y", "z"};
    string fixed[3] = '{"z", "x", "y"};
    s.sort();
    check_str("sort 0", s[0], "a");
    check_str("sort 1", s[1], "b");
    check_str("sort 2", s[2], "b");
    check_str("sort 3", s[3], "c");
    s.rsort();
    check_str("rsort 0", s[0], "c");
    check_str("rsort 3", s[3], "a");
    x.reverse();
    check_str("reverse 0", x[0], "z");
    check_str("reverse 1", x[1], "y");
    check_str("reverse 2", x[2], "x");
    // Lengths of w: 3 1 2 2; equal keys keep their order.
    w.sort() with (item.len());
    check_str("sort len 0", w[0], "a");
    check_str("sort len 1", w[1], "bb");
    check_str("sort len 2", w[2], "dd");
    check_str("sort len 3", w[3], "ccc");
    w.rsort() with (item.len());
    check_str("rsort len 0", w[0], "ccc");
    check_str("rsort len 1", w[1], "bb");
    check_str("rsort len 2", w[2], "dd");
    check_str("rsort len 3", w[3], "a");
    fixed.sort();
    check_str("fixed 0", fixed[0], "x");
    check_str("fixed 1", fixed[1], "y");
    check_str("fixed 2", fixed[2], "z");
    x.shuffle();
    check_int("shuffle size", x.size(), 3);
    x.sort();
    check_str("shuffle sorted 0", x[0], "x");
    check_str("shuffle sorted 2", x[2], "z");
  endtask

  task automatic reals();
    real q[$] = '{2.5, -1.5, 3.5, -1.5};
    q.sort();
    check_real("sort 0", q[0], -1.5);
    check_real("sort 1", q[1], -1.5);
    check_real("sort 2", q[2], 2.5);
    check_real("sort 3", q[3], 3.5);
    q.rsort();
    check_real("rsort 0", q[0], 3.5);
    check_real("rsort 3", q[3], -1.5);
    q.reverse();
    check_real("reverse 0", q[0], -1.5);
    check_real("reverse 3", q[3], 3.5);
  endtask

  task automatic integers();
    int q[$] = '{5, 3, 9, 6, 1};
    // Keys of item % 4: 1 3 1 2 1; equal keys keep their order.
    q.sort() with (item % 4);
    check_int("rem 0", q[0], 5);
    check_int("rem 1", q[1], 9);
    check_int("rem 2", q[2], 1);
    check_int("rem 3", q[3], 6);
    check_int("rem 4", q[4], 3);
    q.sort() with (-item);
    check_int("neg 0", q[0], 9);
    check_int("neg 4", q[4], 1);
  endtask

  initial begin
    strings();
    reals();
    integers();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_assertion_action_block_locals ====
// IEEE 1800-2023 16.14.1, 9.3.1, 9.3.5: the pass and fail action blocks of
// a concurrent assertion are statements; a labelled or unnamed block in an
// action declares its own locals, and each action runs at every outcome
// the assertion reaches.
module sv_assertion_action_block_locals;
  logic clk = 0;
  logic a = 1;
  int passes;
  int failures_seen;
  int failures;

  always #1 clk = ~clk;

  assert property (@(posedge clk) a)
    begin : act
      int x;
      x = 1;
      passes += x;
    end
  else
    begin : act_failed
      int x;
      x = 1;
      failures_seen += x;
    end

  assert property (@(posedge clk) a)
    begin
      int y;
      y = 2;
      passes += y;
    end
  else
    begin
      int y;
      y = 2;
      failures_seen += y;
    end

  initial begin
    #4 a = 0;
    #2 a = 1;
    #4;
    if (passes == 0 || failures_seen == 0) begin
      $display("FAIL actions passes=%0d failures=%0d", passes, failures_seen);
      failures++;
    end
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule


// ==== bf_sv_associative_front_erase ====
// IEEE 1800-2017 7.8, 7.9: associative arrays used as FIFOs (the smallest
// key deleted while larger keys are added) keep their keys, elements,
// order and size; narrow and wide elements, with copies, deletes in the
// middle and delete-all between rounds, checked against a queue model.
module bf_sv_associative_front_erase;
  int unsigned narrow[int];
  bit [129:0] wide[int];
  logic [63:0] fourstate[longint];
  int model[$];
  int errors = 0;
  int next_key = 0;

  function automatic bit [129:0] wide_of(int k);
    return {k[1:0], 64'(k) * 64'h9E37_79B9_7F4A_7C15, 64'(k) ^ 64'hDEAD_BEEF_0000_0001};
  endfunction

  function automatic void check_all(string where);
    int k;
    int i;
    if (narrow.num() != model.size() || wide.num() != model.size()
        || fourstate.num() != model.size()) begin
      $display("FAIL %s size %0d %0d %0d model %0d", where, narrow.num(), wide.num(),
        fourstate.num(), model.size());
      errors++;
      return;
    end
    i = 0;
    if (narrow.first(k)) begin
      do begin
        if (k != model[i] || narrow[k] != 32'(k * 7 + 1) || wide[k] != wide_of(k)
            || fourstate[longint'(k)] !== {32'(k), 32'hXXXX_0000}) begin
          $display("FAIL %s at %0d key %0d model %0d", where, i, k, model[i]);
          errors++;
          return;
        end
        i++;
      end while (narrow.next(k));
    end
    if (i != model.size()) begin
      $display("FAIL %s walked %0d of %0d", where, i, model.size());
      errors++;
    end
  endfunction

  task automatic push(int count);
    repeat (count) begin
      narrow[next_key] = 32'(next_key * 7 + 1);
      wide[next_key] = wide_of(next_key);
      fourstate[longint'(next_key)] = {32'(next_key), 32'hXXXX_0000};
      model.push_back(next_key);
      next_key += 3;
    end
  endtask

  task automatic pop(int count);
    int k;
    repeat (count) begin
      void'(narrow.first(k));
      if (k != model[0]) begin
        $display("FAIL pop first %0d model %0d", k, model[0]);
        errors++;
      end
      narrow.delete(k);
      wide.delete(k);
      fourstate.delete(longint'(k));
      void'(model.pop_front());
    end
  endtask

  task automatic drop_middle();
    int k;
    k = model[model.size() / 2];
    narrow.delete(k);
    wide.delete(k);
    fourstate.delete(longint'(k));
    model.delete(model.size() / 2);
  endtask

  initial begin
    int unsigned narrow_copy[int];
    bit [129:0] wide_copy[int];
    for (int round = 0; round < 3; round++) begin
      push(40);
      check_all("filled");
      for (int step = 0; step < 50; step++) begin
        pop(1 + step % 3);
        push(2);
        if (step % 7 == 0) drop_middle();
        if (step % 11 == 0) check_all("running");
      end
      check_all("drained");
      narrow_copy = narrow;
      wide_copy = wide;
      pop(10);
      if (narrow_copy.num() != model.size() + 10 || wide_copy.num() != model.size() + 10) begin
        $display("FAIL copy size");
        errors++;
      end
      narrow = narrow_copy;
      wide = wide_copy;
      // (The copies keep the popped keys: put them back in the model.)
      model.delete();
      void'(narrow.first(next_key));
      begin
        int k;
        if (narrow.first(k)) begin
          do model.push_back(k); while (narrow.next(k));
        end
        fourstate.delete();
        foreach (model[i]) fourstate[longint'(model[i])] = {32'(model[i]), 32'hXXXX_0000};
        next_key = model[$] + 3;
      end
      check_all("copied back");
      // Insert below the smallest key after the front moved.
      narrow[model[0] - 1] = 32'((model[0] - 1) * 7 + 1);
      wide[model[0] - 1] = wide_of(model[0] - 1);
      fourstate[longint'(model[0] - 1)] = {32'(model[0] - 1), 32'hXXXX_0000};
      model.push_front(model[0] - 1);
      check_all("below front");
      if (round == 1) begin
        narrow.delete();
        wide.delete();
        fourstate.delete();
        model.delete();
        check_all("cleared");
      end
    end
    $display("keys=%0d", model.size());
    if (errors == 0) $display("PASS");
    else $display("FAIL errors=%0d", errors);
    $finish;
  end
endmodule


// ==== sv_automatic_fork_activation_lifetime_batch59 ====
module sv_automatic_fork_activation_lifetime_batch59;
  integer join_any_after = 0;
  integer join_any_late = 0;
  integer join_any_time_result = 0;
  integer join_all_after = 0;
  integer join_none_late = 0;
  integer recursive_result = 0;
  integer recursive_inner_result = 0;
  integer no_fork_four = 0;
  integer no_fork_five = 0;

  task automatic join_any_shared_activation;
    integer local_value;
    integer time_result;
    local_value = 0;
    fork
      begin
        #1;
        local_value = local_value + 1;
      end
      begin
        #3;
        local_value = local_value + 1;
        join_any_late = local_value;
      end
    join_any
    join_any_after = local_value;
    time_result = 0;
    time_result = $time;
    join_any_time_result = time_result;
    local_value = local_value + 10;
  endtask

  task automatic join_all_nested_join_none;
    integer local_value;
    local_value = 0;
    fork
      begin
        fork
          begin
            #3;
            local_value = local_value + 1;
            join_none_late = local_value;
          end
        join_none
      end
      begin
        #1;
        local_value = local_value + 1;
      end
    join
    join_all_after = local_value;
    local_value = local_value + 10;
  endtask

  task automatic recursive_activation(input integer depth);
    integer local_value;
    local_value = depth;
    if (depth == 2) begin
      fork
        begin
          #1;
          local_value = local_value + 100;
        end
        begin
          recursive_activation(1);
          recursive_result = local_value;
        end
      join
    end else begin
      #2;
      local_value = $time;
      local_value = local_value + 10;
      recursive_inner_result = local_value;
    end
  endtask

  task automatic no_fork_leaf(input integer value);
    integer local_value;
    local_value = value;
    local_value = local_value + 1;
    if (value == 4)
      no_fork_four = local_value;
    else if (value == 5)
      no_fork_five = local_value;
  endtask

  task automatic no_fork_outer(input integer value);
    integer local_value;
    local_value = value;
    no_fork_leaf(local_value);
  endtask

  initial begin
    join_any_shared_activation();
  end

  initial begin
    join_all_nested_join_none();
  end

  initial begin
    recursive_activation(2);
  end

  initial begin
    no_fork_outer(4);
    no_fork_outer(5);
  end

  initial begin
    #5;
    if (join_any_after !== 1 || join_any_late !== 12)
      $fatal(1, "join_any activation did not share caller and sibling updates");
    if (join_any_time_result !== 1)
      $fatal(1, "active shared automatic register write was not visible");
    if (join_all_after !== 1 || join_none_late !== 12)
      $fatal(1, "join_all activation did not retain its nested join_none child");
    if (recursive_result !== 102 || recursive_inner_result !== 12)
      $fatal(1, "recursive automatic activation did not restore its caller");
    if (no_fork_four !== 5 || no_fork_five !== 6)
      $fatal(1, "no-fork nested automatic call control failed");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_automatic_fork_frame_batch59 ====
module sv_automatic_fork_frame_batch59;
  integer direct4 = 0;
  integer direct5 = 0;
  integer nested4 = 0;
  integer nested5 = 0;
  integer sequential4 = 0;
  integer sequential5 = 0;

  task automatic delayed_direct(input integer index_value);
    #2;
    if (index_value == 4)
      direct4 = direct4 + 1;
    else if (index_value == 5)
      direct5 = direct5 + 1;
    else
      $fatal(1, "direct fork task received an unexpected index");
  endtask

  task automatic delayed_leaf(input integer index_value);
    #2;
    if (index_value == 4)
      nested4 = nested4 + 1;
    else if (index_value == 5)
      nested5 = nested5 + 1;
    else
      $fatal(1, "nested fork task received an unexpected index");
  endtask

  task automatic delayed_outer(input integer index_value);
    delayed_leaf(index_value);
  endtask

  task automatic delayed_sequential(input integer index_value);
    #1;
    if (index_value == 4)
      sequential4 = sequential4 + 1;
    else if (index_value == 5)
      sequential5 = sequential5 + 1;
    else
      $fatal(1, "sequential task received an unexpected index");
  endtask

  initial begin
    fork
      delayed_direct(4);
      delayed_direct(5);
    join_none
  end

  initial begin
    fork
      delayed_outer(4);
      delayed_outer(5);
    join_none
  end

  // This process has no fork and verifies that the existing native-frame
  // elision remains valid for sequential automatic calls.
  initial begin
    delayed_sequential(4);
    delayed_sequential(5);
    if (sequential4 !== 1 || sequential5 !== 1)
      $fatal(1, "sequential automatic task frames were not preserved");
  end

  initial begin
    #5;
    if (direct4 !== 1 || direct5 !== 1)
      $fatal(1, "forked automatic task frames were not isolated");
    if (nested4 !== 1 || nested5 !== 1)
      $fatal(1, "nested automatic task frames were not isolated");
    if (sequential4 !== 1 || sequential5 !== 1)
      $fatal(1, "no-fork sequential automatic task control failed");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_automatic_fork_join_reuse_batch96 ====
module sv_automatic_fork_join_reuse_batch96;
  reg [7:0] cap [0:7];
  reg clk = 0;
  always #5 clk = ~clk;
  function automatic integer twice(input integer x);
    twice = x * 2;
  endfunction
  // Calls a nested automatic function while its own arguments are live: the
  // return of `twice` must not restore the forking task's context over them.
  function automatic integer chk(input integer n, input integer extra);
    integer k, acc; reg good;
    begin
      good = 1;
      acc = 0;
      for (k = 0; k < n; k = k + 1) begin
        if (cap[k] !== k[7:0]) good = 0;
        acc = acc + twice(extra);
      end
      if (acc != n * extra * 2) good = 0;
      chk = good;
    end
  endfunction
  task automatic run_one(input integer total, input integer tag);
    integer i, di;
    reg ok;
    begin
      fork
        begin : DRV
          for (di = 0; di < total; di = di + 1) @(posedge clk);
        end
        begin : CAP
          i = 0;
          while (i < total) begin
            @(posedge clk); #1;
            cap[i] = i[7:0];
            i = i + 1;
          end
        end
      join
      ok = 1'b1;
      for (i = 0; i < total; i = i + 1)
        if (cap[i] !== i[7:0]) ok = 1'b0;
      if (!chk(total, tag + 3)) ok = 1'b0;
      if (!ok || i !== total)
        $fatal(1, "automatic locals written by fork branches were not visible after join");
    end
  endtask
  initial begin
    run_one(4, 0);
    run_one(6, 1);
    run_one(8, 2);
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_automatic_fork_mailbox_wake_batch59 ====
module sv_automatic_fork_mailbox_wake_batch59;
  integer mailbox_owner_after = -1;
  integer mailbox_reader_after = -1;
  integer mailbox_late_before = -1;
  integer mailbox_late_after = -1;
  integer no_fork_mailbox_value = -1;
  mailbox #(int) fork_mailbox;
  mailbox #(int) no_fork_mailbox;

  task automatic mailbox_join_any_context;
    int local_value;
    local_value = -1;
    fork
      begin
        fork_mailbox.get(local_value);
        local_value = local_value + 1;
        mailbox_reader_after = local_value;
      end
      begin
        #1;
        fork_mailbox.put(42);
        #1;
      end
      begin
        #4;
        mailbox_late_before = local_value;
        local_value = local_value + 100;
        mailbox_late_after = local_value;
      end
    join_any
    mailbox_owner_after = local_value;
    local_value = local_value + 10;
  endtask

  task automatic no_fork_mailbox_control;
    int local_value;
    no_fork_mailbox.put(5);
    no_fork_mailbox.get(local_value);
    no_fork_mailbox_value = local_value;
  endtask

  initial begin
    fork_mailbox = new(1);
    mailbox_join_any_context();
  end

  initial begin
    no_fork_mailbox = new(1);
    no_fork_mailbox_control();
  end

  initial begin
    #5;
    if (mailbox_reader_after !== 43 || mailbox_owner_after !== 43)
      $fatal(1, "mailbox wake result did not reach the reader and join_any owner");
    if (mailbox_late_before !== 53 || mailbox_late_after !== 153)
      $fatal(1, "automatic mailbox activation did not retain late sibling updates");
    if (no_fork_mailbox_value !== 5)
      $fatal(1, "no-fork automatic mailbox control failed");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_automatic_fork_typed_context_controls_batch59 ====
module sv_automatic_fork_typed_context_controls_batch59;
  event ordered_first;
  event ordered_second;
  event reversed_first;
  event reversed_second;

  string string_join_any_value;
  string string_late_before;
  string string_late_after;
  int queue_join_any_size;
  int queue_join_any_first;
  int queue_join_any_second;
  int queue_late_before_size;
  int queue_late_before_first;
  int queue_late_before_second;
  int queue_late_before_third;
  int queue_late_after_size;
  int queue_late_after_last;
  int wait_order_success_join_any;
  int wait_order_success_late_before;
  int wait_order_success_late_after;
  int wait_order_failure_join_any;
  int wait_order_failure_late_before;
  int wait_order_failure_late_after;
  string no_fork_string;
  int no_fork_queue_size;
  int no_fork_queue_first;
  int no_fork_queue_second;

  task automatic string_fork_context;
    string local_text;
    local_text = "seed";
    fork
      begin
        #1;
        local_text = {local_text, ":early"};
      end
      begin
        #3;
        string_late_before = local_text;
        local_text = {local_text, ":late"};
        string_late_after = local_text;
      end
    join_any
    string_join_any_value = local_text;
    local_text = {local_text, ":owner"};
  endtask

  task automatic queue_fork_context;
    int local_values[$];
    local_values.delete();
    local_values.push_back(7);
    fork
      begin
        #1;
        local_values.push_back(8);
      end
      begin
        #3;
        queue_late_before_size = local_values.size();
        queue_late_before_first = local_values[0];
        queue_late_before_second = local_values[1];
        queue_late_before_third = local_values[2];
        local_values.push_back(9);
        queue_late_after_size = local_values.size();
        queue_late_after_last = local_values[3];
      end
    join_any
    queue_join_any_size = local_values.size();
    queue_join_any_first = local_values[0];
    queue_join_any_second = local_values[1];
    local_values.push_back(10);
  endtask

  task automatic wait_order_success_context;
    int local_result;
    local_result = 0;
    fork
      begin
        wait_order(ordered_first, ordered_second) begin
          local_result = local_result + 1;
        end else begin
          local_result = local_result + 10;
        end
      end
      begin
        #1;
        -> ordered_first;
        #1;
        -> ordered_second;
        #1;
      end
      begin
        #4;
        wait_order_success_late_before = local_result;
        local_result = local_result + 100;
        wait_order_success_late_after = local_result;
      end
    join_any
    wait_order_success_join_any = local_result;
    local_result = local_result + 10;
  endtask

  task automatic wait_order_failure_context;
    int local_result;
    local_result = 0;
    fork
      begin
        wait_order(reversed_first, reversed_second) begin
          local_result = local_result + 1;
        end else begin
          local_result = local_result + 10;
        end
      end
      begin
        #1;
        -> reversed_second;
        #1;
        -> reversed_first;
        #1;
      end
      begin
        #4;
        wait_order_failure_late_before = local_result;
        local_result = local_result + 100;
        wait_order_failure_late_after = local_result;
      end
    join_any
    wait_order_failure_join_any = local_result;
    local_result = local_result + 10;
  endtask

  task automatic no_fork_typed_control;
    string local_text;
    int local_values[$];
    local_text = "plain";
    local_values.delete();
    local_values.push_back(3);
    local_values.push_back(4);
    no_fork_string = local_text;
    no_fork_queue_size = local_values.size();
    no_fork_queue_first = local_values[0];
    no_fork_queue_second = local_values[1];
  endtask

  initial begin
    string_fork_context();
  end

  initial begin
    queue_fork_context();
  end

  initial begin
    wait_order_success_context();
  end

  initial begin
    wait_order_failure_context();
  end

  initial begin
    no_fork_typed_control();
  end

  initial begin
    #5;
    if (string_join_any_value != "seed:early"
        || string_late_before != "seed:early:owner"
        || string_late_after != "seed:early:owner:late")
      $fatal(1, "automatic string context lost caller or late-sibling updates");
    if (queue_join_any_size !== 2 || queue_join_any_first !== 7
        || queue_join_any_second !== 8 || queue_late_before_size !== 3
        || queue_late_before_first !== 7 || queue_late_before_second !== 8
        || queue_late_before_third !== 10 || queue_late_after_size !== 4
        || queue_late_after_last !== 9)
      $fatal(1, "automatic queue context lost caller or late-sibling updates");
    if (wait_order_success_join_any !== 1
        || wait_order_success_late_before !== 11
        || wait_order_success_late_after !== 111)
      $fatal(1, "suspended shared context lost successful wait_order result");
    if (wait_order_failure_join_any !== 10
        || wait_order_failure_late_before !== 20
        || wait_order_failure_late_after !== 120)
      $fatal(1, "suspended shared context lost failed wait_order result");
    if (no_fork_string != "plain" || no_fork_queue_size !== 2
        || no_fork_queue_first !== 3 || no_fork_queue_second !== 4)
      $fatal(1, "no-fork automatic string or queue control failed");
    $display("PASS");
  end
endmodule


// ==== be_f_be16_17_interface_actuals ====
// IEEE 1800-2017 23.3.2.4: `.*` connects each port to the same-named object,
// an interface instance or interface port too (found F-BE-16: an interface
// port left unbound). 23.3.3.5: an instance array's interface port connected
// to an interface array of as many elements takes its own element, also for
// a subarray `bb[1]` or a slice `ba[1:2]` (found F-BE-17: subarray refused).
// Values checked on Vivado xsim 2025.2.1.
interface be_f_be16_bus (input logic clk);
  logic [7:0] d;
endinterface
module be_f_be16_leaf (be_f_be16_bus b);
  logic [7:0] v;
  always_comb v = b.d;
endmodule
module be_f_be16_arrb (be_f_be16_bus ba);
  logic [7:0] v;
  always_comb v = ba.d;
endmodule
module be_f_be16_mid (be_f_be16_bus b);
  be_f_be16_leaf l3 (.*);
endmodule
module be_f_be16_17_interface_actuals;
  logic clk = 0;
  be_f_be16_bus b (clk);
  be_f_be16_bus ba [3] (clk);
  be_f_be16_bus bb [2][2] (clk);
  be_f_be16_leaf p3 (.*);
  be_f_be16_mid n1 (.b(b));
  be_f_be16_arrb w [3] (.*);
  be_f_be16_leaf a2 [2] (.b(bb[1]));
  be_f_be16_leaf a3 [2] (.b(ba[1:2]));
  initial begin
    b.d = 5; ba[0].d = 1; ba[1].d = 2; ba[2].d = 3;
    bb[0][0].d = 4; bb[0][1].d = 6; bb[1][0].d = 7; bb[1][1].d = 8;
    #1;
    if (p3.v === 8'd5 && n1.l3.v === 8'd5
        && w[0].v === 8'd1 && w[1].v === 8'd2 && w[2].v === 8'd3
        && a2[0].v === 8'd7 && a2[1].v === 8'd8
        && a3[0].v === 8'd2 && a3[1].v === 8'd3)
      $display("PASS");
    else
      $display("FAIL: %0d %0d %0d %0d %0d %0d %0d %0d %0d", p3.v, n1.l3.v,
        w[0].v, w[1].v, w[2].v, a2[0].v, a2[1].v, a3[0].v, a3[1].v);
    $finish;
  end
endmodule


// ==== sv_bits_anonymous_packed_struct_batch58 ====
module b58_bits_anonymous_packed_struct;
  struct packed { int x; shortint y; } value;

  initial begin
    if ($bits(struct packed { int x; shortint y; }) != 48)
      $fatal(1, "$bits of anonymous packed struct data type");
    if ($bits(value) != 48)
      $fatal(1, "$bits of packed struct expression");
    if ($bits(union packed { byte bytes; logic [7:0] bits; }) != 8)
      $fatal(1, "$bits of ordinary packed union data type");
    if ($bits(value + 48'd1) != 48)
      $fatal(1, "$bits of packed struct expression result");
    if ($bits(int) != 32)
      $fatal(1, "$bits of existing built-in data type argument");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_block_imported_typedef_visibility_batch59 ====
package b59_unit_type_pkg;
  typedef logic [7:0] value_t;
endpackage

package b59_outer_block_type_pkg;
  typedef logic signed [3:0] value_t;
endpackage

package b59_inner_block_type_pkg;
  typedef logic [1:0] value_t;
endpackage

package b59_packed_alias_shape_pkg;
  typedef logic signed [3:0] nibble_t;
  typedef nibble_t [1:0] pair_t;
endpackage

module b59_block_imported_typedef_visibility;
  import b59_unit_type_pkg::*;
  import b59_packed_alias_shape_pkg::*;
  typedef value_t unit_import_t;
  unit_import_t unit_value;

  initial begin : outer_scope
    import b59_outer_block_type_pkg::*;
    typedef value_t outer_t;
    outer_t outer_value;
    nibble_t signed_alias_value;
    pair_t pair_value;
    nibble_t [2:0] packed_value;
    logic signed [5:2] explicit_signed_value;
    logic [5:2] explicit_unsigned_value;
    unit_value = 8'hFF;
    signed_alias_value = 4'hF;
    pair_value = 8'hB2;
    packed_value = 12'hB2F;
    explicit_signed_value = 4'hF;
    explicit_unsigned_value = 4'hF;
    outer_value = 4'hB;
    if ($bits(outer_value) != 4 || outer_value !== 4'hB
        || !(outer_value < 0))
      $fatal(1, "current block import did not shadow the unit import");
    begin : inherited_scope
      typedef value_t inherited_t;
      inherited_t inherited_value;
      inherited_value = 4'hA;
      if ($bits(inherited_value) != 4 || inherited_value !== 4'hA
          || !(inherited_value < 0))
        $fatal(1, "nearest block import did not shadow the unit import");
    end
    begin : nearest_scope
      import b59_inner_block_type_pkg::*;
      typedef value_t nearest_t;
      nearest_t nearest_value;
      nearest_value = 2'h2;
      if ($bits(nearest_value) != 2 || nearest_value !== 2'h2
          || nearest_value < 0)
        $fatal(1, "nearest nested block import was not selected");
      if ($bits(outer_value) !== 32'd4 || (outer_value < 0) !== 1'b1)
        $fatal(1, "outer declaration type changed under nested import");
    end
    if ($bits(unit_value) != 8 || unit_value < 0)
      $fatal(1, "unit-level type import control failed");
    if ($bits(signed_alias_value) != 4 || !(signed_alias_value < 0))
      $fatal(1, "selected typedef signedness was not retained");
    if ($bits(pair_value) != 8 || pair_value[1] !== 4'hB
        || pair_value[0] !== 4'h2)
      $fatal(1, "typedef packed dimensions were not retained");
    if ($bits(packed_value) != 12 || packed_value[2] !== 4'hB
        || packed_value[0] !== 4'hF)
      $fatal(1, "use-site packed dimensions were not retained");
    if ($bits(explicit_signed_value) != 4
        || !(explicit_signed_value < 0)
        || $bits(explicit_unsigned_value) != 4
        || explicit_unsigned_value < 0)
      $fatal(1, "explicit built-in range or signedness was not retained");
    $display("PASS");
  end
endmodule


// ==== sv_block_typedef_patterns ====
// IEEE 1800-2023 6.18: a typedef declared in a procedural block or a
// function names one type; every variable declared with it has that type,
// so a typed assignment pattern of it (10.9) assigns to the variable, and
// the literals of a block enumeration typedef are declared once (6.19).
// $bits of a typed assignment pattern is the width of its type (20.6.2).
module sv_block_typedef_patterns;
  typedef logic [7:0] byte_t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  int failures;

  function automatic int bump(input int v);
    typedef int unsigned count_t;
    count_t c;
    c = count_t'(v) + 1;
    return c;
  endfunction

  initial begin
    typedef enum logic [1:0] { RED, GREEN, BLUE } color_t;
    typedef struct packed { logic [2:0] x; logic y; } nib_t;
    typedef struct { int i; byte b; } rec_t;
    typedef logic [3:0] n_t;
    color_t color;
    nib_t nib;
    rec_t rec;
    n_t n;
    byte_t widened;

    color = GREEN;
    nib = nib_t'{3'd5, 1'b1};
    rec = rec_t'{i: 9, b: 8'd10};
    n = 4'hF;
    widened = byte_t'(nib);
    if (color.name() != "GREEN" || color != 2'd1) failures++;
    if (nib != 4'hB || widened != 8'h0B) failures++;
    if (rec.i != 9 || rec.b != 8'd10) failures++;
    if ($bits(n) != 4 || $bits(nib) != 4) failures++;
    if ($bits(nib_t'{3'd1, 1'b0}) != 4) failures++;
    if ($bits(pair_t'{4'h1, 4'h2}) != 8) failures++;
    if (bump(4) != 5) failures++;
    begin
      typedef logic [1:0] n_t;
      n_t inner;
      inner = 2'b11;
      if ($bits(inner) != 2 || inner != 2'd3) failures++;
    end

    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule


// ==== sv_block_wildcard_import_event_shadow_batch58 ====
package b58_block_import_event_pkg;
  event wake;
endpackage

module b58_block_import_event_shadow;
  event wake;
  time imported_wake_time;
  time local_wake_time;

  initial begin : imported_waiter
    import b58_block_import_event_pkg::*;
    @wake;
    imported_wake_time = $time;
  end

  initial begin : local_waiter
    @wake;
    local_wake_time = $time;
  end

  initial begin
    #1 -> b58_block_import_event_pkg::wake;
    #2 -> wake;
    #1;
    if (imported_wake_time == 1 && local_wake_time == 3)
      $display("PASS");
    else
      $fatal(1, "block imported event shadowing failed: imported=%0t local=%0t",
             imported_wake_time, local_wake_time);
    $finish;
  end
endmodule


// ==== sv_blocks_run_on_own_events_only ====
//
// A process runs only on its own events (IEEE 1800-2023 9.4.2). Each module
// below joins such a process to other combinational logic of its module, so
// an event of that logic must not run it too.

// `c` and `b` are not in the event list of y: y keeps the b of a's event.
module partial_list(input logic a, c, input logic [3:0] b, output logic [3:0] y, z);
    always @(a) y = b;
    always @(c) z = y;
endmodule

// The same between continuous assignments.
module between_assigns(input logic a, input logic [3:0] x, output logic [3:0] y,
    output wire [3:0] z);
    wire [3:0] w;
    assign w = x;
    always @(a) y = w;
    assign z = y;
endmodule

// Bits of b outside the listed part-select are no event (9.4.2).
module listed_part(input logic c, input logic [7:0] b, output logic [7:0] y, z);
    always @(b[3:0]) y = b;
    always @(c) z = y;
endmodule

// An always block waits first (9.2.2.1): b never changes, y stays x.
module waits_first(input logic c, output logic [3:0] y1, y2, output wire [3:0] z1, z2);
    logic [3:0] b = 4'd1;
    always @(b) y1 = b;
    always @* y2 = b;
    assign z1 = y1 ^ {4{c}};
    assign z2 = y2 ^ {4{c}};
endmodule

// An array element that no event names.
module listed_array(input logic a, c, input logic [3:0] v, input logic w,
    output logic [3:0] y, z);
    logic [3:0] m[4];
    always @(w) m[1] = v;
    always @(a) y = m[1];
    always @(c) z = y;
endmodule

// Counters in the elements of one array.
module counters(input logic a, b, output int n0, n1);
    int cnt[4];
    always @(a) cnt[0]++;
    always @(b) cnt[1] += 1;
    assign n0 = cnt[0];
    assign n1 = cnt[1];
endmodule

// Blocks that do react to all they read, with a temporary and a latch.
module full_lists(input logic en, input logic [7:0] a, output logic [7:0] y, q,
    output wire [7:0] z);
    logic [7:0] t;
    always_comb begin
        t[3:0] = a[7:4];
        t[7:4] = a[3:0];
        if (t[4]) y = t;
        else y = t + 8'd1;
    end
    always_latch if (en) q = y;
    assign z = q ^ 8'd1;
endmodule

module sv_blocks_run_on_own_events_only;
    logic a = 0, c = 0, w = 0, en = 1;
    logic [3:0] b = 1;
    logic [7:0] wide = 8'h11;
    logic [3:0] py, pz, by, ay, az, wy1, wy2;
    wire [3:0] bz, wz1, wz2;
    logic [7:0] ly, lz, fy, fq;
    wire [7:0] fz;
    int n0, n1, errors = 0;
    partial_list u_partial(.a, .c, .b, .y(py), .z(pz));
    between_assigns u_between(.a, .x(b), .y(by), .z(bz));
    listed_part u_part(.c, .b(wide), .y(ly), .z(lz));
    waits_first u_first(.c, .y1(wy1), .y2(wy2), .z1(wz1), .z2(wz2));
    listed_array u_array(.a, .c, .v(b), .w, .y(ay), .z(az));
    counters u_counters(.a, .b(c), .n0, .n1);
    full_lists u_full(.en, .a(wide), .y(fy), .q(fq), .z(fz));

    task check(input string name, input logic [31:0] got, want);
        if (got !== want) begin
            errors++;
            $display("%s: got %h, want %h", name, got, want);
        end
    endtask

    initial begin
        #1 w = 1;
        check("waits_first y1 at start", {28'b0, wy1}, 32'h0000000x);
        check("waits_first y2 at start", {28'b0, wy2}, 32'h0000000x);
        #1 a = 1;
        #1 b = 7;
        wide[0] = 0;
        #1 w = 0;
        #1 wide[7] = 1;
        #1 c = 1;
        #1;
        check("partial_list y", {28'b0, py}, 32'd1);
        check("partial_list z", {28'b0, pz}, 32'd1);
        check("between_assigns y", {28'b0, by}, 32'd1);
        check("between_assigns z", {28'b0, bz}, 32'd1);
        check("listed_part y", {24'b0, ly}, 32'h10);
        check("listed_part z", {24'b0, lz}, 32'h10);
        check("waits_first y1", {28'b0, wy1}, 32'h0000000x);
        check("waits_first y2", {28'b0, wy2}, 32'h0000000x);
        check("waits_first z1", {28'b0, wz1}, 32'h0000000x);
        check("waits_first z2", {28'b0, wz2}, 32'h0000000x);
        check("listed_array y", {28'b0, ay}, 32'd1);
        check("listed_array z", {28'b0, az}, 32'd1);
        check("counters n0", n0, 1);
        check("counters n1", n1, 1);
        check("full_lists y", {24'b0, fy}, 32'h0a);
        check("full_lists q", {24'b0, fq}, 32'h0a);
        check("full_lists z", {24'b0, fz}, 32'h0b);
        en = 0;
        #1 wide = 8'h25;
        #1;
        check("full_lists y later", {24'b0, fy}, 32'h52);
        check("full_lists q later", {24'b0, fq}, 32'h0a);
        if (errors == 0) $display("PASS");
        else $fatal(1, "%0d wrong values", errors);
        $finish;
    end
endmodule


// ==== sv_bounded_queue_function_conversion ====
// IEEE 1800-2017 7.10.5: a bounded queue keeps its first elements when a
// larger queue value is assigned to it.
module sv_bounded_queue_function_conversion;
  typedef int bounded_queue_t[$:1];

  function automatic bounded_queue_t make_bounded_queue();
    return '{1, 2, 3};
  endfunction

  int result[$];
  int smaller[$:0];

  initial begin
    result = make_bounded_queue();
    if (result.size() != 2 || result[0] != 1 || result[1] != 2) begin
      $fatal(1, "bounded queue conversion produced the wrong elements");
    end
    smaller = make_bounded_queue();
    if (smaller.size() != 1 || smaller[0] != 1) begin
      $fatal(1, "bounded queue assignment did not truncate the function result");
    end
    $display("PASS");
  end
endmodule
