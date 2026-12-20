// fsim: top=sv_two_state_member_reads std=2017
// SPDX-License-Identifier: Apache-2.0
// A two-state member read out of a four-state packed structure converts x and z to 0 (IEEE 1800-2017
// 7.2.1, 6.3.1), whether the structure is a class property, a queue's element, a variable or a
// function's result; so does a character of a string made from a vector (6.16). An element of events
// that does not exist is a null event (7.4.5).
module sv_two_state_member_reads;
  typedef struct packed { bit [7:0] a; logic [3:0] l; } pair_t;
  class holder;
    pair_t p;
  endclass

  holder h = new;
  pair_t whole, queue[$];
  logic [11:0] unknown = 'x;
  logic [15:0] letters;
  string text;
  event first, events[$];
  int failures = 0;

  function automatic pair_t made();
    pair_t result;
    result = unknown;
    return result;
  endfunction
  function automatic void check(logic [31:0] actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %b, expected %b", what, actual, expected);
    end
  endfunction

  initial begin
    h.p = unknown;
    check(h.p.a, 0, "member of a class property");
    check(h.p.a[7:4], 0, "part of a member of a class property");
    check({h.p.a, 2'b01}, 1, "concatenated member of a class property");
    whole = unknown;
    check(whole.a, 0, "member of a variable");
    queue.push_back(unknown);
    check(queue[0].a, 0, "member of a queue element");
    check(made().a, 0, "member of a function result");
    if (h.p.l !== 4'bx) begin
      failures++;
      $display("FAIL the four-state member is %b", h.p.l);
    end
    whole = unknown;
    whole.a += 1;
    check(whole.a, 1, "compound assignment of a member");
    letters = 16'b0100_00x1_0100_0010;  // "A" where two-state, "B"
    text = string'(letters);
    check(text.getc(0), "A", "character of a string");
    check(text.len(), 2, "length of a string");
    letters = {8'bxxxx_xxxx, "C"};
    text = string'(letters);
    check(text.len(), 1, "a character of unknown bits is dropped");
    events.push_back(first);
    check(events[0] == first, 1, "event element");
    check(events[1] == null, 1, "missing event element");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
