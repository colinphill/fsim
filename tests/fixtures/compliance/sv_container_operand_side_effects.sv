// fsim: top=sv_container_operand_side_effects std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.4, 7.8, 7.10.2, 8.4, 13.4.1: a function called in the
// argument of a container method, in an index or in an assigned value may
// itself change the container. What it changes stays: the method or the
// assignment changes the container the function leaves. The container is a
// variable, a property of an object, a member of a structure, an element of
// another container, or a packed element of which a part is assigned. An
// index is evaluated once.
module sv_container_operand_side_effects;
  typedef struct packed {
    logic [7:0] a, b;
  } pair_t;
  typedef struct {
    int q[$];
    int m[string];
  } store_t;
  class holder;
    int q[$];
    int m[string];
    int by_number[int];
    string names[$];
    store_t s;
    function int fib(int n);
      string key;
      key = $sformatf("%0d", n);
      if (n < 2)
        return n;
      if (!m.exists(key))
        m[key] = fib(n - 1) + fib(n - 2);
      return m[key];
    endfunction
    function string next_name();
      return names.pop_front();
    endfunction
  endclass

  holder h;
  store_t ls;
  store_t many[];
  int lq[$];
  int nested[$][$];
  pair_t packed_queue[$];
  pair_t packed_fixed[2];
  pair_t packed_map[int];
  int memo[int];
  string words[2][$];
  string text;
  int calls;
  int i;
  int failures;

  // Changes the first element, or an entry, of every container.
  function automatic int touch(int value);
    calls++;
    h.q[0] = 6;
    h.m["k"] = 4;
    h.by_number[7] = 4;
    h.s.q[0] = 6;
    h.s.m["k"] = 4;
    ls.q[0] = 6;
    ls.m["k"] = 4;
    many[0].q[0] = 6;
    lq[0] = 6;
    nested[0][0] = 6;
    packed_queue[0].a = 8'h05;
    packed_fixed[0].a = 8'h05;
    packed_map[0].a = 8'h05;
    return value;
  endfunction

  function automatic int fib(int n);
    if (n < 2)
      return n;
    if (!memo.exists(n))
      memo[n] = fib(n - 1) + fib(n - 2);
    return memo[n];
  endfunction

  task reset();
    h = new;
    h.q = '{0, 0};
    h.s.q = '{0, 0};
    ls.q = '{0, 0};
    ls.m.delete();
    many = new[1];
    many[0].q = '{0, 0};
    lq = '{0, 0};
    nested = '{'{0, 0}};
    packed_queue = '{16'h0000};
    packed_fixed = '{16'h0000, 16'h0000};
    packed_map.delete();
    packed_map[0] = 16'h0000;
    calls = 0;
  endtask

  task automatic check(string what, string got, string want);
    if (got != want) begin
      $display("FAIL %s: got %s want %s", what, got, want);
      failures++;
    end
    if (calls > 1) begin
      $display("FAIL %s: %0d calls", what, calls);
      failures++;
    end
    reset();
  endtask

  initial begin
    i = 1;
    reset();
    // Methods of a queue.
    lq.push_back(touch(9));
    check("push_back", $sformatf("%p", lq), "'{6,0,9}");
    lq.push_front(touch(9));
    check("push_front", $sformatf("%p", lq), "'{9,6,0}");
    lq.insert(i, touch(9));
    check("insert", $sformatf("%p", lq), "'{6,9,0}");
    lq.delete(touch(1));
    check("delete", $sformatf("%p", lq), "'{6}");
    h.q.push_back(touch(9));
    check("object push_back", $sformatf("%p", h.q), "'{6,0,9}");
    h.q.insert(i, touch(9));
    check("object insert", $sformatf("%p", h.q), "'{6,9,0}");
    h.q.delete(touch(1));
    check("object delete", $sformatf("%p", h.q), "'{6}");
    h.s.q.push_back(touch(9));
    check("object member push_back", $sformatf("%p", h.s.q), "'{6,0,9}");
    ls.q.push_front(touch(9));
    check("member push_front", $sformatf("%p", ls.q), "'{9,6,0}");
    many[0].q.push_back(touch(9));
    check("element member push_back", $sformatf("%p", many[0].q), "'{6,0,9}");
    many[touch(0)].q.push_back(9);
    check("index of the receiver", $sformatf("%p", many[0].q), "'{6,0,9}");
    nested[touch(0)].push_back(9);
    check("index of the queue", $sformatf("%p", nested), "'{'{6,0,9}}");
    i = nested[touch(0)].pop_front();
    check("popped queue", $sformatf("%p %0d", nested, i), "'{'{0}} 6");
    i = 1;
    // Elements.
    h.q[i] = touch(9);
    check("object element", $sformatf("%p", h.q), "'{6,9}");
    h.q[touch(1)] = 9;
    check("object element index", $sformatf("%p", h.q), "'{6,9}");
    h.q[i] += touch(9);
    check("object element update", $sformatf("%p", h.q), "'{6,9}");
    h.m["j"] = touch(9);
    check("object entry", $sformatf("%p", h.m), "'{\"j\":9,\"k\":4}");
    h.by_number[3] = touch(9);
    check("object number entry", $sformatf("%p", h.by_number), "'{3:9,7:4}");
    h.s.q[touch(1)] = 9;
    check("object member index", $sformatf("%p %p", h.s.q, h.s.m), "'{6,9} '{\"k\":4}");
    ls.q[touch(1)] = 9;
    check("member index", $sformatf("%p %p", ls.q, ls.m), "'{6,9} '{\"k\":4}");
    many[0].q[touch(1)] = 9;
    check("element member index", $sformatf("%p", many[0].q), "'{6,9}");
    nested[0][i] = touch(9);
    check("nested element", $sformatf("%p", nested), "'{'{6,9}}");
    nested[0][touch(1)] = 9;
    check("nested element index", $sformatf("%p", nested), "'{'{6,9}}");
    i = h.q[touch(0)];
    check("object read", $sformatf("%0d", i), "6");
    i = 1;
    // Parts of a packed element.
    packed_queue[0][3:0] = touch(9);
    check("queue part", $sformatf("%h", packed_queue[0]), "0509");
    packed_queue[0][i] = touch(1);
    check("queue bit", $sformatf("%h", packed_queue[0]), "0502");
    packed_fixed[0][3:0] = touch(9);
    check("array part", $sformatf("%h", packed_fixed[0]), "0509");
    packed_map[0][3:0] = touch(9);
    check("map part", $sformatf("%h", packed_map[0]), "0509");
    packed_queue[touch(0)][3:0] = 4'h9;
    check("queue part index", $sformatf("%h", packed_queue[0]), "0509");
    // The container is an operand of its own change.
    lq = '{1, 2, 3};
    lq.push_back(lq.pop_front());
    check("rotate", $sformatf("%p", lq), "'{2,3,1}");
    lq = '{1, 2, 3};
    lq[0] = lq.pop_back();
    check("pop into an element", $sformatf("%p", lq), "'{3,2}");
    h.q = '{1, 2, 3};
    h.q.push_back(h.q.pop_front());
    check("object rotate", $sformatf("%p", h.q), "'{2,3,1}");
    // Queues of strings held by an object and by another array.
    h.names = '{"a", "b", "c", "d"};
    h.names.push_back(h.names.pop_front());
    check("string rotate", $sformatf("%p", h.names), "'{\"b\",\"c\",\"d\",\"a\"}");
    h.names = '{"a", "b", "c"};
    text = h.names.pop_back();
    text = {text, h.next_name()};
    check("string pops", $sformatf("%s %p", text, h.names), "ca '{\"b\"}");
    words[1] = '{"x", "y"};
    text = words[i].pop_front();
    check("string array pop", $sformatf("%s %p", text, words[1]), "x '{\"y\"}");
    // Memo tables that recursive functions fill.
    check("memo", $sformatf("%0d %0d", fib(20), memo.num()), "6765 19");
    check("object memo", $sformatf("%0d %0d", h.fib(20), h.m.num()), "6765 19");
    if (failures == 0)
      $display("PASS");
    else
      $fatal(1, "%0d failures", failures);
    $finish;
  end
endmodule
