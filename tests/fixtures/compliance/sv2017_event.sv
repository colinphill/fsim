// fsim: top=sv_event_array_indexed_batch59 top=sv_event_array_scope_batch59 top=sv_event_containers top=top top=sv_event_objects top=sv_expression_widths top=top_c1 top=top_c4 top=sv_function_statements top=top_c5 top=generated_scope_callable_top top=sv_hierarchical_references top=sv_hierarchy_format_shared_instances top=sv_imported_union_member_writes top=sv_inherited_class_typedefs top=sv_instance_validation_specialized top=sv_interface_class_types top=sv_interface_port_task_statics top=sv_interface_ports_and_waits top=sv_intra_assignment_event_values std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_event_array_indexed_batch59 ====
module sv_event_array_indexed_batch59;
  event scalar_before, ranged_events[5:4], scalar_after;
  event zero_events[2];

  int wake4 = 0;
  int wake5 = 0;
  int scalar_wakes = 0;
  int descending_static_wakes = 0;
  int zero_wakes = 0;
  logic first_fire = 0;
  logic second_fire = 0;
  logic first_seen;
  logic second_seen;

  sv_event_array_owner first_owner(first_fire, first_seen);
  sv_event_array_owner second_owner(second_fire, second_seen);

  task automatic wait_dynamic(input int index_value);
    @(ranged_events[index_value]);
    if (index_value == 4)
      wake4++;
    else if (index_value == 5)
      wake5++;
  endtask

  task automatic trigger_dynamic(input int index_value);
    -> ranged_events[index_value];
  endtask

  always @(ranged_events[5])
    descending_static_wakes++;
  always @(scalar_before)
    scalar_wakes++;
  always @(scalar_after)
    scalar_wakes++;
  always @(zero_events[0])
    zero_wakes++;

  initial begin
    fork
      wait_dynamic(4);
      wait_dynamic(5);
    join_none

    #1 trigger_dynamic(4);
    #1;
    if (wake4 != 1 || wake5 != 0)
      $fatal(1, "event-array trigger woke the wrong indexed waiter");

    #1 trigger_dynamic(5);
    #1;
    if (wake4 != 1 || wake5 != 1 || descending_static_wakes != 1)
      $fatal(1, "event-array wait did not wake on its selected event");

    -> ranged_events[5];
    -> zero_events[0];
    -> scalar_before;
    -> scalar_after;
    #1;
    if (zero_wakes != 1 || scalar_wakes != 2
        || descending_static_wakes != 2)
      $fatal(1, "static event-array or adjacent scalar event failed");

    #1 first_fire = 1'b1;
    #1;
    if (first_seen !== 1'b1 || second_seen !== 1'b0)
      $fatal(1, "event arrays in separate instances were not independent");
    #1 second_fire = 1'b1;
    #1;
    if (first_seen !== 1'b1 || second_seen !== 1'b1)
      $fatal(1, "the second instance event array did not trigger");

    $display("PASS");
    $finish;
  end
endmodule

module sv_event_array_owner(input logic fire, output logic observed);
  event owner_events[1:0];

  initial observed = 1'b0;
  always @(owner_events[1])
    observed = 1'b1;
  always @(fire)
    if (fire)
      -> owner_events[1];
endmodule


// ==== sv_event_array_scope_batch59 ====
module b59_event_scope_leaf #(parameter integer ACTIVE = 0);
  event ev[2];
  integer parent_hits = 0;

  for (genvar i = 0; i < 2; ++i) begin : parent_waiters
    initial begin
      @(ev[i]);
      parent_hits = parent_hits + 1;
    end
  end

  for (genvar g = 0; g < 2; ++g) begin : shadowed
    event ev[2];
    integer local_hits = 0;
    for (genvar j = 0; j < 2; ++j) begin : nested_waiters
      initial begin
        @(ev[j]);
        local_hits = local_hits + 1;
      end
    end
    initial begin
      #2;
      if (g == ACTIVE)
        ->ev[0];
      #1;
      if (local_hits != (g == ACTIVE ? 1 : 0))
        $fatal(1, "generated event arrays crossed sibling or instance scopes");
    end
  end

  initial begin
    #1;
    ->ev[ACTIVE];
    #1;
    if (parent_hits != 1)
      $fatal(1, "ancestor event array did not preserve instance identity");
    ->ev[1 - ACTIVE];
    #1;
    if (parent_hits != 2)
      $fatal(1, "ancestor event array elements did not wake independently");
  end
endmodule

module sv_event_array_scope_batch59;
  b59_event_scope_leaf #(.ACTIVE(0)) first();
  b59_event_scope_leaf #(.ACTIVE(1)) second();
  initial begin
    #5;
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_event_containers ====
// An element of a queue, dynamic array or associative array of events holds a handle to an event's
// synchronization object (IEEE 1800-2017 6.17, 7.5, 7.8, 7.10, 15.5.5): it is triggered, waited for
// and compared as the event it was given, an element of an event array among them.
module sv_event_containers;
  event a, b, list[3], queue[$], dynamic[], by_name[string];
  int hits[6];
  int failures = 0;

  function automatic void check(int actual, int expected, string what);
    if (actual != expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction
  task automatic count(event e, int slot);
    forever begin @e; hits[slot]++; end
  endtask

  initial begin
    queue.push_back(a);
    queue.push_back(list[2]);
    queue.push_front(list[0]);
    queue.insert(1, b);  // list[0], b, a, list[2]
    check(queue.size(), 4, "size");
    check(queue[2] == a, 1, "queue[2] == a");
    check(queue[1] == b, 1, "queue[1] == b");
    check(queue[1] == a, 0, "queue[1] == a");
    check(queue[3] == list[2], 1, "queue[3] == list[2]");
    dynamic = new[2];
    dynamic[0] = b;
    dynamic[1] = a;
    check(dynamic[0] == b, 1, "dynamic[0] == b");
    check(dynamic[1] == b, 0, "dynamic[1] == b");
    by_name["x"] = list[1];
    check(by_name["x"] == list[1], 1, "by_name[x] == list[1]");
    fork
      count(queue[0], 0);
      count(queue[1], 1);
      count(queue[2], 2);
      count(queue[3], 3);
      count(dynamic[1], 4);
      count(by_name["x"], 5);
    join_none
    #1 ->a;
    #1 ->list[2];
    #1 ->list[0];
    #1 ->list[1];
    #1 ->queue[1];
    #1;
    check(hits[0], 1, "queue[0]");
    check(hits[1], 1, "queue[1]");
    check(hits[2], 1, "queue[2]");
    check(hits[3], 1, "queue[3]");
    check(hits[4], 1, "dynamic[1]");
    check(hits[5], 1, "by_name[x]");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_event_iff_guards_ab4 ====
// A guard on one event of a multi-event control (IEEE 1800-2023 9.4.2.3,
// 16.14.6 example): `@(posedge clk iff en or posedge rst)` wakes at a posedge
// of clk only while en is 1, and at every posedge of rst. The wake tests the
// guard of the event that fired.
//
// Derivation. clk starts 0 and toggles every 5, so its posedges are at 5, 15,
// 25, 35 and 45. en is 1 in [12, 22) and [32, 42) (set at 12, cleared at 22,
// set at 32, cleared at 42). rst pulses high at 26 and 36 and low at 28 and
// 38. The simulation ends at 52.
//  - n1: `posedge clk iff en or posedge rst`: clk at 15 and 35 (en is 1), rst
//    at 26 and 36: 4 wakes.
//  - n2: `posedge clk iff en or posedge rst iff en`: clk at 15 and 35, rst at
//    36 only (en is 0 at 26): 3 wakes.
//  - n3: a statement-level control in a loop, `@(posedge clk iff en or
//    posedge rst iff !en)`: clk at 15 and 35, rst at 26 only (en is 1 at 36):
//    3 wakes.
//  - n4: the same as n1 in an always_ff: 4 wakes.
//  - 16.14.6: in the last procedure `rst` is used in the body, so `posedge
//    rst` cannot be the inferred clock and the clock is `posedge clk iff rst
//    == 0`: the inferred cover counts the same attempts as the one that
//    writes that clock, and there are some (the posedges 5, 15, 25, 35, 45,
//    at none of which rst is 1).
module top;
  logic clk = 0, rst = 0, en = 0, q = 0;
  int n1 = 0, n2 = 0, n3 = 0, n4 = 0, cv_inf = 0, cv_exp = 0;

  always #5 clk = ~clk;
  initial begin
    #12 en = 1;
    #10 en = 0;
    #10 en = 1;
    #10 en = 0;
  end
  initial begin
    #26 rst = 1;
    #2 rst = 0;
    #8 rst = 1;
    #2 rst = 0;
  end

  always @(posedge clk iff en or posedge rst) n1++;
  always @(posedge clk iff en or posedge rst iff en) n2++;
  always begin
    @(posedge clk iff en or posedge rst iff !en);
    n3++;
  end
  always_ff @(posedge clk iff en or posedge rst) n4 <= n4 + 1;

  always @(posedge clk iff rst == 0 or posedge rst) begin
    q <= rst ? 0 : 1;
    cv_inf_p: cover property (1'b1) cv_inf++;
    cv_exp_p: cover property (@(posedge clk iff rst == 0) 1'b1) cv_exp++;
  end

  initial begin
    #52;
    if (n1 != 4 || n2 != 3 || n3 != 3 || n4 != 4) begin
      $display("FAIL n1=%0d n2=%0d n3=%0d n4=%0d", n1, n2, n3, n4);
    end else if (cv_inf != cv_exp || cv_inf == 0) begin
      $display("FAIL cover %0d %0d", cv_inf, cv_exp);
    end else begin
      $display("PASS");
    end
    // The clock runs forever; the check ends the run.
    $finish;
  end
endmodule


// ==== sv_event_objects ====
// An event variable holds a handle to a synchronization object (IEEE 1800-2017 6.17, 15.5.5): an
// argument, a class property and an element of a queue name the event they were given, also when it
// is a module's event, and a trigger through any of them is the same event's. A wait on a list of
// events, or on an expression with a triggered state, resumes whichever way the event is declared.
module sv_event_objects;
  class holder;
    event done;
    int count;
    holder next;
    function new(event e = null);
      if (e != null) done = e;
    endfunction
    function bit fired();
      return done.triggered;
    endfunction
    function bit holds(event e);
      return done == e;
    endfunction
    task await();
      @(done or next.done);
    endtask
  endclass

  event start, other, list[3], alias_event;
  logic level = 0;
  holder h = new, given;
  event queue[$];
  int failures = 0, position = 1;
  int by_argument, by_element, by_property, in_list, named_in_list, element_in_list, dynamic_in_list,
      property_in_list, argument_in_list, guarded, from_expression, from_function, local_expression,
      queue_in_list, module_wait, module_always, method_list, nested_triggered;

  always @(start) module_always++;

  function automatic void check(int actual, int expected, string what);
    if (actual != expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction
  task automatic wait_for(event e, ref int hits);
    @(e);
    hits++;
  endtask
  task automatic wait_either(event e, ref int hits);
    forever begin @(e or level); hits++; end
  endtask
  task automatic fire(event e);
    ->e;
  endtask
  task automatic fire_later(event e);
    ->>e;
  endtask

  initial begin
    automatic event own;
    h.next = new;
    given = new(start);
    queue.push_back(start);
    queue.push_back(list[2]);
    queue.push_back(h.done);
    alias_event = start;

    // The same event or not (15.5.5.3).
    check(start == other, 0, "start == other");
    check(start != other, 1, "start != other");
    check(start == alias_event, 1, "start == alias_event");
    check(start == null, 0, "start == null");
    check(given.holds(start), 1, "given.holds(start)");
    check(given.holds(other), 0, "given.holds(other)");
    check(queue[1] == list[2], 1, "queue[1] == list[2]");
    check(queue[1] == list[position], 0, "queue[1] == list[position]");

    fork
      wait_for(start, by_argument);
      begin @(queue[1]); by_element++; end
      begin @(given.done); by_property++; end
      forever begin @(h.done or h.next.done); in_list++; end
      forever begin @(other or h.done); named_in_list++; end
      forever begin @(list[0] or list[2]); element_in_list++; end
      forever begin @(list[position] or level); dynamic_in_list++; end
      forever begin @(h.count or h.done); property_in_list++; end
      wait_either(other, argument_in_list);
      forever begin @(h.done iff h.count == 2 or level); guarded++; end
      begin wait (h.done.triggered || h.count == 9); from_expression = $time; end
      begin wait (h.fired()); from_function = $time; end
      begin wait (own.triggered && level === 0); local_expression = $time; end
      forever begin @(queue[0] or queue[2]); queue_in_list++; end
      begin @start; module_wait++; end
      begin h.await(); method_list++; end
      begin wait (h.next.done.triggered); nested_triggered = $time; end
    join_none

    #1 ->start;                       // 1
    #1 ->h.done;                      // 2
    #1 ->h.next.done;                 // 3
    #1 fire(other);                   // 4
    #1 ->list[2];                     // 5
    #1 ->list[1];                     // 6
    #1 ->list[0];                     // 7
    #1 ->own;                         // 8
    #1 h.count = 2;                   // 9
    #1 ->>h.done;                     // 10
    #1 fire(queue[0]);                // 11
    #1 fire_later(given.done);        // 12
    #1;
    check(by_argument, 1, "an argument's event");
    check(by_element, 1, "a queue element's event");
    check(by_property, 1, "a property's event");
    check(in_list, 3, "h.done or h.next.done");
    check(named_in_list, 3, "other or h.done");
    check(element_in_list, 2, "list[0] or list[2]");
    check(dynamic_in_list, 1, "list[position] or level");
    check(property_in_list, 3, "h.count or h.done");
    check(argument_in_list, 1, "an argument's event or level");
    check(guarded, 1, "h.done iff h.count == 2");
    check(from_expression, 2, "h.done.triggered || h.count == 9");
    check(from_function, 2, "h.fired()");
    check(local_expression, 8, "own.triggered && level === 0");
    check(queue_in_list, 5, "queue[0] or queue[2]");
    check(module_wait, 1, "start");
    check(module_always, 3, "always @(start)");
    check(method_list, 1, "a method's list");
    check(nested_triggered, 3, "h.next.done.triggered");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_expression_widths ====
// IEEE 1800-2017 11.8.2: a value extends to its target by its own
// signedness (assignments and task/function arguments); 6.24.1: a cast
// evaluates its operand in the cast's width; 11.6.1: sized arithmetic in a
// constant condition overflows its width; 6.19: an enumeration literal has
// its enumeration's width even when its value is an unsized integer.
module sv_expression_widths;
  typedef enum logic [2:0] { P = 0, W = 3'd1, E, N, S } dirs_t;
  typedef logic [7:0] byte_t;
  bit [11:0] packed_dirs = {N, E, W, P};
  int failures = 0;
  logic [7:0] seen;

  task automatic note(input signed [7:0] value);
    seen = value;
  endtask

  initial begin
    logic signed [7:0] s;
    logic [7:0] u;
    logic one;
    logic [1:0] amount;
    s = 3'b111;
    if (s !== 8'h07) failures++;
    s = 3'sb111;
    if (s !== 8'hff) failures++;
    u = 3'sb111;
    if (u !== 8'hff) failures++;
    note(3'b111);
    if (seen !== 8'h07) failures++;
    note(3'sb111);
    if (seen !== 8'hff) failures++;
    one = 1'b1;
    amount = 2'd2;
    u = byte_t'(one << amount);
    if (u !== 8'b100) failures++;
    if ((4'd15 + 4'd1) != 4'd0) failures++;
    if ((4'sd2 * 4'sd8) != 4'd0) failures++;
    if ($bits(P) != 3 || packed_dirs !== 12'o3210) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_extern_forkjoin_ab4 ====
// `extern forkjoin task` (IEEE 1800-2023 25.7.3, 25.7.4): several module
// instances export one interface task, and a call behaves as
//   fork top.m1.a.count; top.m2.a.count; join
// so it runs every body, in parallel, and returns when the last one ends.
//
// Derivation of the expected values:
//  - sb.count() at time 0 runs m1's and m2's body once each: m1.hits == 1 and
//    m2.hits == 1.
//  - the interface's own process calls `count;` at time 5 (25.7.4 calls it by
//    its simple name from the interface): hits == 2 each by time 6.
//  - sb.add(5) at time 10 forks m1.add (waits #2, adds 5 * 1) and m2.add
//    (waits #1, adds 5 * 10); the call returns when the slower body ends, at
//    time 12: m1.acc == 5 and m2.acc == 50.
interface bus_if;
  extern forkjoin task count();
  extern forkjoin task add(input int v);
  modport target(export count, add);
  initial begin
    #5;
    count;
  end
endinterface

module mem #(parameter int K = 1, parameter int D = 1) (bus_if.target a);
  int hits = 0;
  int acc = 0;
  task a.count();
    hits++;
  endtask
  task a.add(input int v);
    #D;
    acc += v * K;
  endtask
endmodule

module top_c1;
  bus_if sb ();
  mem #(1, 2) m1 (sb.target);
  mem #(10, 1) m2 (sb.target);
  bit ok = 1;

  initial begin
    sb.count();
    if (m1.hits != 1 || m2.hits != 1) begin
      $display("FAIL count %0d %0d", m1.hits, m2.hits);
      ok = 0;
    end
    #6;
    if (m1.hits != 2 || m2.hits != 2) begin
      $display("FAIL interface call %0d %0d", m1.hits, m2.hits);
      ok = 0;
    end
    #4;
    sb.add(5);
    if ($time != 12) begin
      $display("FAIL join time %0t", $time);
      ok = 0;
    end
    if (m1.acc != 5 || m2.acc != 50) begin
      $display("FAIL add %0d %0d", m1.acc, m2.acc);
      ok = 0;
    end
    if (ok) $display("PASS");
  end
endmodule


// ==== sv_extern_forkjoin_disable_ac4 ====
// The effect of a disable on an `extern forkjoin task` (IEEE 1800-2023
// 25.7.4): referenced via the interface instance, all task calls are
// disabled; referenced via a module instance, only the call to that module
// instance is.
//
// Derivation of the expected values (m1's body waits 10, m2's waits 20):
//  - A call sb.slow(1) starts at 0 and `disable sb.slow` runs at 5. Via the
//    interface it ends every body: m1.done and m2.done stay 0, and the call,
//    which returns when the last body ends, returns at 5 (r1 == 5).
//  - A call sb.slow(3) starts at 100 and `disable m1.a.slow` runs at 105.
//    Via the module instance it ends m1's body only: m1.done stays 0, m2's
//    body ends at 120 and adds 3, and the call returns at 120 (r2 == 120).
interface bus_if_c2;
  extern forkjoin task slow(input int v);
  modport target(export slow);
endinterface

module mem_c3 #(parameter int D = 10) (bus_if_c2.target a);
  int done = 0;
  task a.slow(input int v);
    #D;
    done += v;
  endtask
endmodule

//  - A call m1.a.slow(7) at 200 goes through the module instance (25.7.4): it
//    runs m1's body only. m1.done becomes 7, m2.done stays 3, and the call
//    returns at 210 (r3 == 210).
module top_c4;
  bus_if_c2 sb ();
  mem_c3 #(10) m1 (sb.target);
  mem_c3 #(20) m2 (sb.target);
  int r1 = -1, r2 = -1, r3 = -1;

  initial begin
    sb.slow(1);
    r1 = $time;
  end
  initial begin
    #5 disable sb.slow;
  end

  initial begin
    #100;
    sb.slow(3);
    r2 = $time;
  end
  initial begin
    #105 disable m1.a.slow;
  end

  initial begin
    #200;
    m1.a.slow(7);
    r3 = $time;
  end

  initial begin
    #240;
    if (r1 != 5 || m1.done != 7 || m2.done != 3 || r2 != 120 || r3 != 210)
      $display("FAIL r1=%0d r2=%0d r3=%0d m1.done=%0d m2.done=%0d",
          r1, r2, r3, m1.done, m2.done);
    else
      $display("PASS");
  end
endmodule


// ==== sv_function_statements ====
// IEEE 1800-2017 13.4.1: a void function called as a statement, and a
// non-void function result discarded with void'(); 6.5: a variable written
// by procedural statements in several processes takes the last write.
module sv_function_statements;
  int calls = 0;
  int last;
  logic [3:0] lanes = 4'b0000;
  int failures = 0;

  function void bump(int amount);
    calls += amount;
  endfunction

  function int record(int value);
    last = value;
    return value * 2;
  endfunction

  initial begin
    bump(2);
    bump(3);
    void'(record(7));
    if (calls != 5) begin
      $display("FAIL: void function statements calls=%0d", calls);
      failures++;
    end
    if (last != 7) begin
      $display("FAIL: discarded function result last=%0d", last);
      failures++;
    end
  end

  initial #1 lanes[0] = 1'b1;
  initial #2 lanes[3:2] = 2'b11;
  initial #3 last = 11;

  initial begin
    #4;
    if (lanes !== 4'b1101 || last != 11) begin
      $display("FAIL: procedural writers lanes=%b last=%0d", lanes, last);
      failures++;
    end
    if (failures == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== sv_gate_array_parameter_bounds_batch89 ====
// Gate-instance arrays (IEEE 1800-2017 28.3.5, 28.3.6) whose bounds are
// parameter expressions, with vector terminals split across the instances,
// a scalar terminal shared by all, and concatenations giving each instance
// one operand; array query functions of a fixed-size net are constant
// (20.7).
module gates #(parameter W = 4) (input wire [W-1:0] a, input wire [W-1:0] e,
    input wire en, output wire [W-1:0] y, output wire [W-1:0] z,
    output wire [W-1:0] q);
  localparam int L = $left(y);
  bufif1 ba[W-1:0] (y, a, e);
  bufif0 bb[W-1:0] (y, ~a, e);
  and ga[L:0] (z, a, en);
  not gn[0:3] ({q[0], q[1], q[2], q[3]}, {a[3], a[2], a[1], a[0]});
endmodule

module top_c5;
  reg [5:0] a, e;
  reg en;
  wire [5:0] y, z, q;
  gates #(.W(6)) g (.a(a), .e(e), .en(en), .y(y), .z(z), .q(q));
  bit ok = 1;
  initial begin
    a = 6'b101100; e = 6'b111000; en = 1;
    #1;
    if (y !== 6'b101011 || z !== 6'b101100 || q[3:0] !== 4'b1100) begin
      $display("FAIL %b %b %b", y, z, q);
      ok = 0;
    end
    en = 0; e = 6'b000111;
    #1;
    if (y !== 6'b010100 || z !== 6'b000000) begin
      $display("FAIL %b %b", y, z);
      ok = 0;
    end
    if (ok) $display("PASS");
  end
endmodule


// ==== sv_generated_scope_callable_batch58_20261013 ====
module generated_scope_callable_leaf #(
  parameter bit USE_LEFT = 1'b0
)(
  output logic [3:0] function_value,
  output logic [3:0] branch_result_value,
  output logic [3:0] case_result_value,
  output logic [3:0] task_value,
  output logic [3:0] loop_task_value,
  output logic [3:0] mixed_then_value,
  output logic [3:0] mixed_else_value
);
  generate
    for (genvar lane = 0; lane < 1; lane = lane + 1) begin : loop_scope
      task automatic write_loop_value(output logic [3:0] value);
        value = 4'h9;
      endtask

      initial loop_scope.write_loop_value(loop_task_value);
    end

    // Different genvar iterations select different conditional arms. The
    // selected-generate set is unit-wide, so both arm IDs can be present.
    for (genvar mixed_lane = 0; mixed_lane < 2; mixed_lane = mixed_lane + 1) begin : mixed_loop
      if (mixed_lane == 0) begin : mixed_route
        task automatic write_then(output logic [3:0] value);
          value = 4'h6;
        endtask

        initial mixed_route.write_then(mixed_then_value);
      end else begin : mixed_route
        task automatic write_else(output logic [3:0] value);
          value = 4'h9;
        endtask

        initial mixed_route.write_else(mixed_else_value);
      end
    end

    if (USE_LEFT) begin : route
      function automatic logic [3:0] compute(input logic [3:0] value);
        return value + 4'h1;
      endfunction

      function automatic logic [3:0] branch_result(input logic unused);
        branch_result = 4'h3;
      endfunction

      task automatic write_value(output logic [3:0] value);
        value = 4'h5;
      endtask
    end else begin : route
      function automatic logic [3:0] compute(input logic [3:0] value);
        return value + 4'h2;
      endfunction

      function automatic logic [3:0] branch_result(input logic unused);
        branch_result = 4'h4;
      endfunction

      task automatic write_value(output logic [3:0] value);
        value = 4'hc;
      endtask
    end
  endgenerate

  generate
    case (USE_LEFT)
      1'b1: begin : case_route
        function automatic logic [3:0] case_result(input logic unused);
          case_result = 4'h6;
        endfunction
      end
      default: begin : case_route
        function automatic logic [3:0] case_result(input logic unused);
          case_result = 4'h7;
        endfunction
      end
    endcase
  endgenerate

  initial begin
    function_value = route.compute(4'ha);
    branch_result_value = route.branch_result(1'b0);
    case_result_value = case_route.case_result(1'b0);
    route.write_value(task_value);
  end
endmodule

module generated_scope_callable_top;
  logic [3:0] left_function;
  logic [3:0] left_branch_result;
  logic [3:0] left_case_result;
  logic [3:0] left_task;
  logic [3:0] left_loop_task;
  logic [3:0] left_mixed_then;
  logic [3:0] left_mixed_else;
  logic [3:0] right_function;
  logic [3:0] right_branch_result;
  logic [3:0] right_case_result;
  logic [3:0] right_task;
  logic [3:0] right_loop_task;
  logic [3:0] right_mixed_then;
  logic [3:0] right_mixed_else;

  generated_scope_callable_leaf #(.USE_LEFT(1'b1)) left (
    .function_value(left_function),
    .branch_result_value(left_branch_result),
    .case_result_value(left_case_result),
    .task_value(left_task),
    .loop_task_value(left_loop_task),
    .mixed_then_value(left_mixed_then),
    .mixed_else_value(left_mixed_else)
  );
  generated_scope_callable_leaf #(.USE_LEFT(1'b0)) right (
    .function_value(right_function),
    .branch_result_value(right_branch_result),
    .case_result_value(right_case_result),
    .task_value(right_task),
    .loop_task_value(right_loop_task),
    .mixed_then_value(right_mixed_then),
    .mixed_else_value(right_mixed_else)
  );

  initial begin
    #1;
    if (left_function !== 4'hb || left_branch_result !== 4'h3
        || left_case_result !== 4'h6 || left_task !== 4'h5
        || right_function !== 4'hc || right_branch_result !== 4'h4
        || right_case_result !== 4'h7 || right_task !== 4'hc
        || left_loop_task !== 4'h9 || right_loop_task !== 4'h9
        || left_mixed_then !== 4'h6 || right_mixed_then !== 4'h6
        || left_mixed_else !== 4'h9 || right_mixed_else !== 4'h9) begin
      $fatal(1, "generated callable selected the wrong branch");
    end
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_hierarchical_references ====
// IEEE 1800-2017 23.6-23.8: downward, upward, and $root hierarchical
// references for reads and writes.
module sv_hierarchical_references_leaf(input logic [31:0] value);
  wire [31:0] doubled = value * 2;
  logic [7:0] scratch = 8'd3;
  logic [31:0] seen_parent;
  initial #1 seen_parent = sv_hierarchical_references.base;
endmodule

module sv_hierarchical_references;
  logic [31:0] base = 32'd7;
  sv_hierarchical_references_leaf leaf (.value(base));
  initial begin
    #2;
    if (leaf.doubled !== 32'd14) $display("FAIL doubled=%0d", leaf.doubled);
    else if ($root.sv_hierarchical_references.leaf.scratch !== 8'd3)
      $display("FAIL scratch");
    else if (leaf.seen_parent !== 32'd7) $display("FAIL upward");
    else begin
      leaf.scratch = 8'd42;
      #1;
      if (leaf.scratch === 8'd42) $display("PASS");
      else $display("FAIL write");
    end
  end
endmodule


// ==== sv_hierarchy_format_shared_instances ====
// IEEE 1800-2023 21.2.1.6: %m prints the hierarchical name of the scope that
// calls the task, so each instance of one module prints its own path, also
// where the instances share one parameterization or come from a generate loop.
module sv_hierarchy_format_leaf(input logic go, input int fd);
  always @(posedge go) $fwrite(fd, "%m\n");
endmodule

module sv_hierarchy_format_shared_instances;
  logic [3:0] go;
  int fd;
  int reader;
  int length;
  string line;
  string expected[4];

  sv_hierarchy_format_leaf a(go[0], fd);
  sv_hierarchy_format_leaf b(go[1], fd);
  for (genvar i = 0; i < 2; ++i) begin : g
    sv_hierarchy_format_leaf leaf(go[2 + i], fd);
  end

  initial begin
    expected[0] = "sv_hierarchy_format_shared_instances.a";
    expected[1] = "sv_hierarchy_format_shared_instances.b";
    expected[2] = "sv_hierarchy_format_shared_instances.g[0].leaf";
    expected[3] = "sv_hierarchy_format_shared_instances.g[1].leaf";
    go = '0;
    fd = $fopen("sv_hierarchy_format_shared_instances.txt", "w");
    for (int i = 0; i < 4; ++i) begin
      #1 go[i] = 1'b1;
    end
    #1 $fclose(fd);
    reader = $fopen("sv_hierarchy_format_shared_instances.txt", "r");
    for (int i = 0; i < 4; ++i) begin
      length = $fgets(line, reader);
      if (length == 0 || line != {expected[i], "\n"})
        $fatal(1, "instance %0d printed %s", i, line);
    end
    $fclose(reader);
    $display("PASS");
  end
endmodule


// ==== sv_imported_union_member_writes ====
// A delayed write to a member of an object an import makes visible (IEEE 1800-2017 26.3, 7.3, 9.4.5), an
// element of an array of packed unions or structures. The lookup self-check (FSIM_VERIFY_LOOKUP_INDEXES=1)
// stopped on these; a normal run was right before.
package sv_imported_union_objects;
    typedef union packed { logic [7:0] whole; logic [1:0][3:0] halves; } cell_t;
    typedef struct packed { logic [3:0] high; logic [3:0] low; } pair_t;
    cell_t cells [0:2];
    pair_t pairs [0:1];
endpackage

module sv_imported_union_member_writes;
    import sv_imported_union_objects::*;
    logic [7:0] value = 8'hA5;
    initial begin
        cells[1].whole <= #1 value;
        cells[2].halves <= #2 8'h3C;
        pairs[1].low <= #1 4'h9;
        pairs[1].high <= #2 4'h6;
        value = 8'h00;
        #3;
        if (cells[0] !== 'x || cells[1] !== 8'hA5 || cells[2] !== 8'h3C
            || pairs[1] !== 8'h69)
            $fatal(1, "%h %h %h %h", cells[0], cells[1], cells[2], pairs[1]);
        $display("PASS");
        $finish;
    end
endmodule


// ==== sv_inherited_class_typedefs ====
// A class inherits the typedefs of its base classes, with the specialization
// each extends clause names; they hide the items of the same name outside the
// class (IEEE 1800-2017 8.13, 8.25, 23.9). `C::t` names the class C visible
// there, whatever classes of that name other modules declare (8.23).
package sv_inherited_class_typedefs_pkg;
  class item;
    int value;
    function new(int v = 0);
      value = v;
    endfunction
  endclass
  class base;
    typedef enum {NEVER, STARTED, FINISHED} state;
    typedef int number;
  endclass
  class holder #(type T = int, int W = 4) extends base;
    typedef T item_t;
    typedef logic [W-1:0] vector;
  endclass
  class middle extends holder#(item, 6);
  endclass
endpackage

module sv_inherited_class_typedefs_first(output int total);
  class node;
    typedef byte word;
    typedef enum {A, B} letter;
  endclass
  node::word value;
  node::letter letter;
  initial begin
    letter = node::B;
    total = $bits(value) + int'(letter);
  end
endmodule

module sv_inherited_class_typedefs_second(output int total);
  class node;
    typedef shortint word;
    typedef enum {X, Y, A, B} letter;
  endclass
  node::word value;
  node::letter letter;
  initial begin
    letter = node::B;
    total = $bits(value) + int'(letter);
  end
endmodule

module sv_inherited_class_typedefs;
  import sv_inherited_class_typedefs_pkg::*;
  typedef byte number;
  typedef byte vector;

  class leaf extends middle;
    state states[int];
    number numbers[$];
    item_t first;
    vector bits;

    function state run(number n);
      vector all;
      item_t made = new(n);
      states[n] = FINISHED;
      numbers.push_back(n);
      first = made;
      all = '1;
      bits = all;
      return states[n];
    endfunction
  endclass

  class generic_leaf #(type T = item) extends holder#(T, 9);
    typedef shortint number;
    item_t made;
    vector bits;
    number own;
    state current;

    function void run();
      made = new(8);
      bits = '1;
      own = '1;
      current = STARTED;
    endfunction
  endclass

  int first_total, second_total;
  sv_inherited_class_typedefs_first first(first_total);
  sv_inherited_class_typedefs_second second(second_total);

  initial begin
    automatic leaf l = new;
    automatic generic_leaf#(item) g = new;
    automatic base::state result = l.run(300);
    automatic bit ok = 1;
    g.run();
    if (result != base::FINISHED || l.numbers[0] != 300 || l.first.value != 300) begin
      $display("FAIL leaf: %0d %0d %0d", result, l.numbers[0], l.first.value);
      ok = 0;
    end
    if ($bits(l.bits) != 6 || l.bits !== 6'h3f || $bits(g.bits) != 9 || g.bits !== 9'h1ff) begin
      $display("FAIL vectors: %0d %b %0d %b", $bits(l.bits), l.bits, $bits(g.bits), g.bits);
      ok = 0;
    end
    if (g.made.value != 8 || $bits(g.own) != 16 || g.current != base::STARTED) begin
      $display("FAIL generic leaf: %0d %0d %0d", g.made.value, $bits(g.own), g.current);
      ok = 0;
    end
    #1;
    if (first_total != 9 || second_total != 19) begin
      $display("FAIL classes of one name: %0d %0d", first_total, second_total);
      ok = 0;
    end
    if (ok)
      $display("PASS");
  end
endmodule


// ==== sv_instance_validation_specialized ====
// IEEE 1800-2023 25.10, 27.5, 6.22.3: each instance is checked with its own
// parameters. A parameter read through an interface port takes the
// connected instance's value; the generate block a decided condition
// leaves out is not elaborated, so its selects and its recursive
// instantiation are not checked.
interface sv_instance_validation_specialized_if #(parameter int W = 4);
  logic [W-1:0] data;
endinterface

module sv_instance_validation_specialized_leaf(
    sv_instance_validation_specialized_if port);
  localparam int N = port.W;
  typedef struct { logic [N-1:0] f; } field_t;
  field_t s;
  logic [N-1:0] copy;
  initial begin
    s = '{f: '1};
    copy = s.f;
  end
endmodule

module sv_instance_validation_specialized_rec #(parameter int D = 3)
    (output int depth);
  if (D > 0) begin : more
    sv_instance_validation_specialized_rec #(D - 1) child(depth);
  end else begin : stop
    assign depth = 7;
  end
endmodule

module sv_instance_validation_specialized_chain #(parameter int DEPTH = 1);
  logic [DEPTH-1:0] r = '1;
  if (DEPTH > 1) begin : wide
    always_comb r[DEPTH-1:1] = r[DEPTH-2:0];
  end
endmodule

module sv_instance_validation_specialized;
  sv_instance_validation_specialized_if #(8) ifc();
  sv_instance_validation_specialized_leaf leaf(ifc);
  int depth;
  sv_instance_validation_specialized_rec #(3) rec(depth);
  sv_instance_validation_specialized_chain #(1) chain();
  int failures;

  initial begin
    #1;
    if ($bits(leaf.copy) != 8 || leaf.copy !== 8'hff) begin
      $display("FAIL interface port parameter %0d %h", $bits(leaf.copy), leaf.copy);
      failures++;
    end
    if (depth != 7) begin
      $display("FAIL recursion depth=%0d", depth);
      failures++;
    end
    if (chain.r !== 1'b1) begin
      $display("FAIL chain");
      failures++;
    end
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule


// ==== sv_interface_class_types ====
// An interface class inherits the typedefs of every interface class it
// extends (IEEE 1800-2017 8.26.3), in its own method types and through its
// class scope (8.23); one reached over two paths is one type (8.26.6.3).
interface class counts_i;
  typedef int count_t;
  pure virtual function count_t total();
endclass

interface class sizes_i;
  typedef byte small_t;
  pure virtual function small_t narrow(small_t value);
endclass

interface class left_i extends counts_i;
endclass

interface class right_i extends counts_i, sizes_i;
endclass

interface class both_i extends left_i, right_i;
  pure virtual function count_t doubled(count_t value);
  pure virtual function small_t lowest();
endclass

class worker implements both_i;
  virtual function int total();
    return 300;
  endfunction
  virtual function byte narrow(byte value);
    return value + 1;
  endfunction
  virtual function int doubled(int value);
    return 2 * value;
  endfunction
  virtual function byte lowest();
    return -5;
  endfunction
endclass

module sv_interface_class_types;
  both_i::count_t wide = 300;
  both_i::small_t tiny = both_i::small_t'(300);
  initial begin
    worker object;
    both_i both;
    right_i right;
    object = new;
    both = object;
    right = both;
    if (both.total() != 300 || both.doubled(200) != 400 || both.lowest() != -5
        || both.narrow(8'd127) != -128 || right.narrow(1) != 2 || right.total() != 300)
      $display("FAIL calls: %0d %0d %0d", both.total(), both.doubled(200), both.lowest());
    else if (wide != 300 || tiny != 44 || $bits(tiny) != 8)
      $display("FAIL types: %0d %0d %0d", wide, tiny, $bits(tiny));
    else
      $display("PASS");
  end
endmodule


// ==== sv_interface_port_task_statics ====
// IEEE 1800-2023 13.3.2, 25.3, 10.4.2: a static task of an interface keeps
// one set of static formals in the interface instance; a call through an
// interface port, directly or from a task of a module called by its
// hierarchical name (23.8), uses the connected instance's formals, which a
// nonblocking assignment may write.
interface sv_interface_port_task_statics_if;
  logic tck = 0;
  logic tdo = 1;
  task tsk(output logic [31:0] data_o, input logic [31:0] data_i);
    @(posedge tck);
    data_o[$size(data_i)-1] <= tdo;
  endtask
endinterface

module sv_interface_port_task_statics_user(sv_interface_port_task_statics_if ifc);
  bit [31:0] r;
  task go();
    bit [31:0] read;
    ifc.tsk(read, '0);
  endtask
  initial begin
    fork
      ifc.tsk(r, '0);
    join_none
  end
endmodule

module sv_interface_port_task_statics;
  sv_interface_port_task_statics_if ifc();
  sv_interface_port_task_statics_user uut(.ifc);
  int failures;

  initial begin
    fork
      uut.go();
    join_none
    #1 ifc.tck = 1;
    #1;
    if (ifc.tsk.data_o[31] !== 1'b1) begin
      $display("FAIL static formal %b", ifc.tsk.data_o[31]);
      failures++;
    end
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule


// ==== sv_interface_ports_and_waits ====
// IEEE 1800-2017 25.5: an interface port array connected element by element,
// and a non-ANSI interface port declared in the module body; 23.3.2.1:
// positional connections follow the header order of non-ANSI ports; 25.9:
// event controls and waits on a virtual interface member; 9.2.2.4: an
// always_ff with an asynchronous reset event; 9.4.2: the edge event.
interface sv_ports_bus;
  logic [7:0] data;
  logic       flag;
endinterface

module sv_ports_array_user (sv_ports_bus ports[2]);
  initial #1 ports[1].data = ports[0].data + 8'd1;
endmodule

module sv_ports_counter (clk, bus, rst_n);
  input clk;
  sv_ports_bus bus;
  input rst_n;
  always_ff @(posedge clk or negedge rst_n)
    if (!rst_n) bus.data <= 8'd0;
    else bus.data <= bus.data + 8'd1;
endmodule

module sv_interface_ports_and_waits;
  sv_ports_bus pair[2] ();
  sv_ports_bus counted ();
  sv_ports_bus watched ();
  virtual sv_ports_bus handle;
  logic clk = 0, rst_n = 1;
  int edges, failures;

  sv_ports_array_user user (.ports(pair));
  sv_ports_counter counter (clk, counted, rst_n);

  always @(edge clk) edges++;

  initial begin
    pair[0].data = 8'd41;
    #2;
    if (pair[1].data != 8'd42) failures++;

    rst_n = 0;
    #1 rst_n = 1;
    repeat (3) begin
      #1 clk = 1;
      #1 clk = 0;
    end
    #1;
    if (counted.data != 8'd3 || edges != 6) failures++;

    handle = watched;
    watched.data = 0;
    watched.flag = 0;
    fork
      begin
        @(handle.data);
        if (handle.data != 8'd7) failures++;
        @(posedge handle.flag);
        wait (handle.data == 8'd9);
      end
      begin
        #1 watched.data = 8'd7;
        #1 watched.flag = 1;
        #1 watched.data = 8'd9;
      end
    join
    if ($time != 13) failures++;

    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_intra_assignment_event_values ====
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
