// fsim: top=sv_macro_continued_comments_batch56 top=sv_mailbox_unpacked_messages top=sv_pattern_nested_type_keys top=sv_process_method_receivers top=sv_random_stability top=sv_randomize_uniform_samples std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 6 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_macro_continued_comments_batch56 ====
// IEEE 1800-2017 22.5.1: continued lines remain part of macro text.
`define COMMENT_SUM(a,b,c) \
  ((a) + /* comment across \
   two physical lines */ (b)) /* another \
\
   continued comment */ * (c)
`define NEXT_VALUE 17
module sv_macro_continued_comments_batch56;
  initial begin
    if (`COMMENT_SUM(1,2,3) != 9 || `NEXT_VALUE != 17)
      $fatal(1, "comment line continuation lost macro tokens");
    $display("PASS");
  end
endmodule
`undef COMMENT_SUM
`undef NEXT_VALUE

// ==== sv_mailbox_unpacked_messages ====
// IEEE 1800-2023 15.4: a mailbox holds messages of any type. Typed and
// typeless mailboxes carry unpacked structures (with string, queue and
// real members), unions, fixed-size, dynamic, queue and associative
// arrays and arrays of queues, between static and automatic variables, a
// task's output formal and a class type parameter's specialization; a
// typeless try_get or try_peek of a message whose type is not equivalent
// returns a negative value (15.4.9, 6.22.2), and blocked get and put
// calls resume with the message.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_mailbox_unpacked_messages;
  typedef struct { string s; int a; } named_t;
  typedef struct { int q[$]; byte b; } holder_t;
  typedef struct { real r; logic [3:0] l; } mixed_t;
  typedef struct { int a; byte b; } plain_t;
  typedef union { int i; bit [31:0] v; } word_t;
  typedef int fixed_t[3];
  typedef int queue_t[$];
  typedef int dynamic_t[];
  typedef string by_name_t[string];
  typedef int by_index_t[int];
  typedef int nested_t[$][$];

  class channel #(type T = int);
    mailbox #(T) box = new;
    task send(T value);
      box.put(value);
    endtask
    task receive(output T value);
      box.get(value);
    endtask
  endclass

  mailbox #(named_t) named_box = new;
  mailbox #(holder_t) holder_box = new;
  mailbox #(mixed_t) mixed_box = new;
  mailbox #(word_t) word_box = new;
  mailbox #(fixed_t) fixed_box = new;
  mailbox #(queue_t) queue_box = new;
  mailbox #(by_name_t) bounded = new(1);
  mailbox any = new;
  fixed_t fixed_static;
  plain_t plain_static;
  int failures;

  task automatic fixed_receive(output fixed_t value);
    fixed_box.get(value);
  endtask
  task automatic fixed_send(input fixed_t value);
    fixed_box.put(value);
  endtask
  task automatic plain_receive(output plain_t value);
    any.get(value);
  endtask

  initial begin
    named_t named, named_got;
    holder_t holder, holder_got;
    mixed_t mixed, mixed_got;
    word_t word, word_got;
    fixed_t fixed_got;
    queue_t queue, queue_got;
    dynamic_t dynamic, dynamic_got;
    by_name_t by_name, by_name_got;
    by_index_t by_index, by_index_got;
    nested_t nested, nested_got;
    plain_t plain_got;
    static channel #(named_t) link = new;
    int got;

    named.s = "hi";
    named.a = 4;
    named_box.put(named);
    named_box.get(named_got);
    `CHECK("structure with a string", named_got.s == "hi" && named_got.a == 4)
    mixed.r = 2.5;
    mixed.l = 4'bx1z0;
    mixed_box.put(mixed);
    mixed_box.get(mixed_got);
    `CHECK("structure with a real", mixed_got.r == 2.5
      && mixed_got.l === 4'bx1z0)
    word.i = 9;
    word_box.put(word);
    word_box.get(word_got);
    `CHECK("union", word_got.i == 9)
    queue = {1, 2, 3, 4};
    queue_box.put(queue);
    queue_box.get(queue_got);
    `CHECK("queue", queue_got.size() == 4 && queue_got[3] == 4)

    fixed_static = '{1, 2, 3};
    fixed_box.put(fixed_static);
    fixed_receive(fixed_got);
    `CHECK("fixed array into an output formal", fixed_got == fixed_t'{1, 2, 3})
    fixed_send(fixed_static);
    fixed_box.get(fixed_got);
    `CHECK("fixed array from an input formal", fixed_got == fixed_t'{1, 2, 3})

    plain_static.a = 7;
    plain_static.b = 8;
    any.put(plain_static);
    plain_receive(plain_got);
    `CHECK("structure into an automatic formal", plain_got.a == 7
      && plain_got.b == 8)

    named.s = "k";
    link.send(named);
    link.receive(named_got);
    `CHECK("class type parameter", named_got.s == "k" && named_got.a == 4)

    any.put(named);
    got = any.try_get(holder_got);
    `CHECK("typeless structure mismatch", got < 0)
    got = any.try_peek(named_got);
    `CHECK("typeless peek", got > 0 && named_got.s == "k" && any.num() == 1)
    any.get(named_got);
    `CHECK("typeless get", named_got.a == 4 && any.num() == 0)
    queue = {5, 6};
    any.put(queue);
    got = any.try_get(dynamic_got);
    `CHECK("queue is not a dynamic array", got < 0)
    got = any.try_get(queue_got);
    `CHECK("typeless queue", got > 0 && queue_got.size() == 2
      && queue_got[1] == 6)
    dynamic = new[3];
    dynamic[2] = 8;
    any.put(dynamic);
    any.get(dynamic_got);
    `CHECK("typeless dynamic array", dynamic_got.size() == 3
      && dynamic_got[2] == 8)
    by_name["x"] = "y";
    any.put(by_name);
    got = any.try_get(by_index_got);
    `CHECK("associative index types differ", got < 0)
    any.get(by_name_got);
    `CHECK("typeless associative array", by_name_got.num() == 1
      && by_name_got["x"] == "y")
    by_index[7] = 70;
    any.put(by_index);
    any.get(by_index_got);
    `CHECK("typeless integral-keyed array", by_index_got[7] == 70)
    word.i = 11;
    any.put(word);
    got = any.try_get(plain_got);
    `CHECK("union is not a structure", got < 0)
    any.get(word_got);
    `CHECK("typeless union", word_got.i == 11)
    nested = '{'{1}, '{2, 3}};
    any.put(nested);
    any.get(nested_got);
    `CHECK("queue of queues", nested_got.size() == 2 && nested_got[1][1] == 3)

    holder.q = {1, 2, 3};
    holder.b = 9;
    fork
      begin
        holder_box.get(holder_got);
        `CHECK("blocked get", $time == 5 && holder_got.q.size() == 3
          && holder_got.b == 9)
      end
      begin
        #5 holder_box.put(holder);
      end
    join

    by_name["z"] = "w";
    bounded.put(by_name);
    got = bounded.try_put(by_name);
    `CHECK("bounded try_put", got == 0)
    fork
      begin
        #3 bounded.get(by_name_got);
        `CHECK("drain", $time == 8 && by_name_got.num() == 2)
      end
      begin
        bounded.put(by_name);
        `CHECK("blocked put", $time == 8)
      end
    join

    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_pattern_nested_type_keys ====
// IEEE 1800-2023 10.9.2: a `type: value` key of a structure assignment
// pattern also sets the members of that type inside the structures and
// arrays its members hold, below the members named or typed at an outer
// level, and `default` sets the rest.
package sv_pattern_nested_type_keys_pkg;
  typedef enum logic [1:0] { BLACK, RED, GREEN } color_t;
  typedef struct { color_t pixels[4]; } line_t;
  typedef struct { line_t line[2]; int count; } screen_t;
endpackage
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_pattern_nested_type_keys;
  import sv_pattern_nested_type_keys_pkg::*;
  typedef struct {
    int A;
    struct { int B; shortint G; } BC1;
  } nested_t;
  nested_t value;
  screen_t screen;
  int failures;

  initial begin
    value = '{shortint: 10, default: 5};
    `CHECK("nested type key", value.A == 5 && value.BC1.B == 5
      && value.BC1.G == 10)
    screen = '{default: '0, color_t: RED};
    `CHECK("type key in an array of structures", screen.line[1].pixels[3] == RED
      && screen.line[0].pixels[0] == RED && screen.count == 0)
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_process_method_receivers ====
// IEEE 1800-2023 9.7: the methods of the process class apply to any
// expression whose type is process: a variable, a class property, an array
// or queue element, a function or class method result, and an element
// popped from a queue (7.10.2.6). status() returns the `state` enum, whose
// name() gives the constant (6.19.5.6). A process killed by a child forked
// with join_none, while its parent kills another, ends like any other.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
module sv_process_method_receivers;
  class holder;
    process p;
    function process get();
      return p;
    endfunction
  endclass
  int failures;
  int ended[6];
  process saved;
  process procs[$];
  process arr[2];
  process waited;
  holder h;
  function automatic process get_saved();
    return saved;
  endfunction
  initial begin
    h = new;
    fork
      begin saved = process::self(); #100 ended[0] = 1; end
      begin procs.push_back(process::self()); #100 ended[1] = 1; end
      begin h.p = process::self(); #100 ended[2] = 1; end
      begin arr[1] = process::self(); #100 ended[3] = 1; end
      begin waited = process::self(); #5 ended[4] = 1; end
      begin arr[0] = process::self(); #100 ended[5] = 1; end
    join_none
    #1;
    `CHECK("function result status", get_saved().status() == process::WAITING)
    `CHECK("method result status", h.get().status() == process::WAITING)
    `CHECK("property status", h.p.status() == process::WAITING)
    `CHECK("element status", arr[1].status() == process::WAITING)
    `CHECK("status name", get_saved().status().name() == "WAITING")
    `CHECK("method status name", h.get().status().name() == "WAITING")
    get_saved().kill();
    procs.pop_front().kill();
    h.get().kill();
    fork arr[1].kill(); join_none
    arr[0].kill();
    #1;
    `CHECK("function result killed", saved.status() == process::KILLED)
    `CHECK("property killed", h.p.status().name() == "KILLED")
    `CHECK("forked kill", arr[1].status() == process::KILLED)
    `CHECK("parent kill", arr[0].status() == process::KILLED)
    h.p = waited;
    h.get().await();
    `CHECK("await through a method", waited.status() == process::FINISHED)
    #200;
    `CHECK("killed processes did not run on",
      ended[0] == 0 && ended[1] == 0 && ended[2] == 0 && ended[3] == 0
        && ended[5] == 0)
    `CHECK("awaited process ended", ended[4] == 1)
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_random_stability ====
// IEEE 1800-2023 18.14.1, 18.13.4, 18.13.5: an object created with new is
// seeded with the next random value of the creating thread and nothing
// else, so two classes of one layout created from one thread state draw the
// same values, and a shallow copy (8.12) is seeded the same way; a forked
// thread is seeded with the next value of its parent;
// every initialization random number generator is seeded with the default
// seed, so two instances of one module seed their static processes and the
// objects of their static initializers alike.
`define CHECK(what, ok) \
  if (!(ok)) begin \
    $display("FAIL %s", what); \
    failures++; \
  end
class sv_random_stability_a;
  rand int x;
  rand bit [7:0] y;
  constraint k { x inside {[1:100]}; }
endclass
class sv_random_stability_b;
  rand int x;
  rand bit [7:0] y;
  constraint k { x inside {[1:100]}; }
endclass
module sv_random_stability_leaf;
  sv_random_stability_a held = new;
  int drawn;
  int solved;
  initial begin
    drawn = $urandom;
    void'(held.randomize());
    solved = held.x;
  end
endmodule
module sv_random_stability;
  sv_random_stability_leaf u0(), u1();
  int failures;

  initial begin
    process self_process;
    string state;
    sv_random_stability_a a;
    sv_random_stability_b b;
    int first;
    int second;
    self_process = process::self();

    state = self_process.get_randstate();
    first = $urandom;
    self_process.set_randstate(state);
    second = $urandom;
    `CHECK("restored thread state", first == second)

    state = self_process.get_randstate();
    a = new;
    self_process.set_randstate(state);
    b = new;
    void'(a.randomize());
    void'(b.randomize());
    `CHECK("object seed is the thread's next value", a.x == b.x && a.y == b.y)

    state = self_process.get_randstate();
    fork first = $urandom; join
    self_process.set_randstate(state);
    fork second = $urandom; join
    `CHECK("forked thread seeded from its parent", first == second)

    begin
      sv_random_stability_a copy0;
      sv_random_stability_a copy1;
      state = self_process.get_randstate();
      copy0 = new a;
      self_process.set_randstate(state);
      copy1 = new a;
      void'(copy0.randomize());
      void'(copy1.randomize());
      `CHECK("shallow copy seeded from the copying thread",
        copy0.x == copy1.x && copy0.y == copy1.y)
    end

    #1;
    `CHECK("instances seed their static processes alike",
      u0.drawn == u1.drawn)
    `CHECK("instances seed their static initializers' objects alike",
      u0.solved == u1.solved && u0.solved >= 1 && u0.solved <= 100)

    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
`undef CHECK

// ==== sv_randomize_uniform_samples ====
// IEEE 1800-2023 18.5.10, 18.12: every combination of legal values is
// equally probable. A 32-bit member under a constraint, an element of a
// random array of structures and a std::randomize variable each draw a
// value of simple bit structure (zero, all ones, one bit set, a low mask)
// or a bound of the range about as rarely as any other value, so 2000
// draws see almost none.
typedef struct { rand bit [31:0] x_c1; } sv_randomize_uniform_samples_t;
class sv_randomize_uniform_samples_c;
  rand sv_randomize_uniform_samples_t items[];
  rand bit [31:0] z;
  constraint order { foreach (items[i]) { if (i > 0) items[i].x_c1 > items[i-1].x_c1; } }
  constraint bound { z > 1000; }
  function new();
    items = new[1];
  endfunction
endclass

module sv_randomize_uniform_samples;
  function automatic bit structured(bit [31:0] v);
    return v == 0 || v == '1 || $onehot(v) || $onehot(v + 1) || v == 1001;
  endfunction
  int failures;

  initial begin
    static sv_randomize_uniform_samples_c object = new;
    bit [31:0] w;
    int seen_x;
    int seen_z;
    int seen_w;
    repeat (2000) begin
      if (!object.randomize()) failures++;
      seen_x += structured(object.items[0].x_c1);
      seen_z += structured(object.z);
      if (!std::randomize(w) with { w > 1000; }) failures++;
      seen_w += structured(w);
    end
    if (seen_x > 2 || seen_z > 2 || seen_w > 2) begin
      $display("FAIL structured draws x=%0d z=%0d w=%0d", seen_x, seen_z, seen_w);
      failures++;
    end
    if (failures == 0) begin
      $display("PASS");
    end
    $finish;
  end
endmodule
