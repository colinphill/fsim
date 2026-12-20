// fsim: top=sv_event_containers std=2017
// SPDX-License-Identifier: Apache-2.0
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
