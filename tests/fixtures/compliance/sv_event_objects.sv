// fsim: top=sv_event_objects std=2017
// SPDX-License-Identifier: Apache-2.0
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
