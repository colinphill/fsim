// fsim: top=sv_class_member_events std=2017
// SPDX-License-Identifier: Apache-2.0
// An event control on a member of a class object, or on a static member, waits for that member's
// value to change, not for the handle (IEEE 1800-2017 9.4.2): packed, string, real, structure and
// class-handle members, the size of a container member, and members reached through other members;
// an edge is an edge of the value's least significant bit. An event member is still triggered.
module sv_class_member_events;
  typedef struct packed { logic [3:0] high, low; } pair_t;
  class item;
    int count;
    logic [7:0] bus;
    logic [99:0] wide;
    string text;
    real ratio;
    pair_t pair;
    int queue[$];
    item next;
    event done;
    static int shared;
    static string shared_text;
    int seen_count, seen_text, seen_shared, seen_shared_text;

    function int twice();
      return count * 2;
    endfunction
    task watch();
      fork
        forever begin @(count); seen_count++; end
        forever begin @(this.text); seen_text++; end
        forever begin @(shared); seen_shared++; end
        forever begin @shared_text; seen_shared_text++; end
      join_none
    endtask
  endclass

  item a = new;
  item b, array[2];
  int failures = 0, reads;
  int count, nested, element, text, ratio, low, size, next, done, nested_done, shared, through_object,
      shared_text, rising, falling, both, wide, guarded, method, either, always_hits, always_expression,
      always_list, repeated;

  always @(a.count) always_hits++;
  always @(a.count + 1) always_expression++;
  always @(a.count, a.text) always_list++;

  function automatic void check(int actual, int expected, string what);
    if (actual != expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  initial begin
    b = a;
    a.bus = 0;
    a.wide = 0;
    a.pair = 0;
    a.next = new;
    array[1] = a;
    a.watch();
    fork
      forever begin @(a.count); count++; end
      forever begin @(a.next.count); nested++; end
      forever begin @(array[1].count); element++; end
      forever begin @(a.text); text++; end
      forever begin @(a.ratio); ratio++; end
      forever begin @(a.pair.low); low++; end
      forever begin @(a.queue.size()); size++; end
      forever begin @(a.next); next++; end
      forever begin @(a.done); done++; end
      forever begin @(a.next.done); nested_done++; end
      forever begin @(item::shared); shared++; end
      forever begin @(a.shared); through_object++; end
      forever begin @(item::shared_text); shared_text++; end
      forever begin @(posedge a.bus); rising++; end
      forever begin @(negedge a.bus); falling++; end
      forever begin @(edge a.bus); both++; end
      forever begin @(a.wide); wide++; end
      forever begin @(a.count iff a.count > 3); guarded++; end
      forever begin @(a.twice()); method++; end
      forever begin @(a.next.count or a.text); either++; end
      begin repeat (2) @(a.count); repeated = $time; end
      begin reads = @(a.count) a.count + 100; end
    join_none
    #1 b.count = 3;
    #1 b.count = 3;
    #1 b.count = 4;
    #1 b.next.count = 1;
    #1 b.text = "new";
    #1 b.text = "new";
    #1 b.ratio = 1.5;
    #1 b.pair.high = 2;
    #1 b.pair.low = 2;
    #1 b.queue.push_back(1);
    #1 b.queue[0] = 7;
    #1 ->b.done;
    #1 ->b.next.done;
    #1 item::shared = 2;
    #1 item::shared_text = "s";
    #1 b.bus = 8'd2;
    #1 b.bus = 8'd1;
    #1 b.bus = 8'bx;
    #1 b.bus = 8'bz;
    #1 b.bus = 8'd4;
    #1 b.wide[98] = 1;
    #1 b.next = new b.next;
    #1;
    check(count, 2, "a.count");
    check(nested, 1, "a.next.count");
    check(element, 2, "array[1].count");
    check(text, 1, "a.text");
    check(ratio, 1, "a.ratio");
    check(low, 1, "a.pair.low");
    check(size, 1, "a.queue.size()");
    check(next, 1, "a.next");
    check(done, 1, "a.done");
    check(nested_done, 1, "a.next.done");
    check(shared, 1, "item::shared");
    check(through_object, 1, "a.shared");
    check(shared_text, 1, "item::shared_text");
    check(rising, 1, "posedge a.bus");
    check(falling, 2, "negedge a.bus");
    check(both, 3, "edge a.bus");
    check(wide, 1, "a.wide");
    check(guarded, 1, "a.count iff");
    check(method, 2, "a.twice()");
    check(either, 2, "a.next.count or a.text");
    check(repeated, 3, "repeat (2) @(a.count)");
    check(reads, 100, "intra-assignment control");
    check(always_hits, 2, "always @(a.count)");
    check(always_expression, 2, "always @(a.count + 1)");
    check(always_list, 3, "always @(a.count, a.text)");
    check(a.seen_count, 2, "count in a method");
    check(a.seen_text, 1, "this.text in a method");
    check(a.seen_shared, 1, "static in a method");
    check(a.seen_shared_text, 1, "static string in a method");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
