// fsim: top=sv_class_member_update_forms
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 11.4.2, 8.9, 8.8, 8.25, 7.10.2 and 7.9.1: a class method
// increments and decrements a static property inside an expression and
// reads the value before or after the step; a property initializer
// `C #(T) h = new(...)` constructs the property's class specialization;
// a method changes a queue and an associative array of class handles held
// by its object (delete, delete(index), push_front, insert, pop_back), and
// the object keeps the changed containers.
// Expected values from the LRM and Vivado xsim 2025.2.1.
class sv_cmuf_item;
  int v;
  function new(int v); this.v = v; endfunction
endclass

class sv_cmuf_base;
  string name;
  function new(string name = ""); this.name = name; endfunction
endclass

class sv_cmuf_pool #(type K = int, type T = sv_cmuf_base) extends sv_cmuf_base;
  T pool[K];
  function new(string name = ""); super.new(name); endfunction
  function int count(); return pool.num(); endfunction
endclass

class sv_cmuf_owner;
  local static int g_id = 5;
  static int g_down = 10;
  int id, pre, down;
  sv_cmuf_pool #(string, sv_cmuf_item) events = new("events");
  sv_cmuf_item q[$];
  sv_cmuf_item m[string];
  function new();
    id = g_id++;
    pre = ++g_id;
    down = g_down--;
  endfunction
  function void fill();
    sv_cmuf_item a = new(1);
    sv_cmuf_item b = new(2);
    sv_cmuf_item c = new(3);
    q.push_back(a);
    q.push_front(b);
    q.insert(1, c);
    m["a"] = a;
    m["b"] = b;
  endfunction
  function void trim();
    q.pop_back();
    q.delete(0);
    m.delete("a");
  endfunction
  function void clear();
    q.delete();
    m.delete();
  endfunction
  function int keys();
    return m.num() * 10 + m.exists("b");
  endfunction
endclass

module sv_class_member_update_forms;
  initial begin
    static sv_cmuf_owner o1 = new;
    static sv_cmuf_owner o2 = new;
    int filled, first, trimmed, kept, keyed, cleared;
    o1.fill();
    filled = o1.q.size();
    first = o1.q[0].v * 100 + o1.q[1].v * 10 + o1.q[2].v;
    o1.trim();
    trimmed = o1.q.size();
    kept = o1.q[0].v;
    keyed = o1.keys();
    o1.clear();
    cleared = o1.q.size() + o1.keys();
    if (o1.id == 5 && o1.pre == 7 && o2.id == 7 && o2.pre == 9
        && o1.down == 10 && o2.down == 9 && sv_cmuf_owner::g_down == 8
        && o1.events.name == "events" && o1.events.count() == 0
        && filled == 3 && first == 231 && trimmed == 1 && kept == 3
        && keyed == 11 && cleared == 0)
      $display("PASS");
    else
      $display("FAIL id=%0d/%0d pre=%0d/%0d down=%0d/%0d/%0d events=%s/%0d filled=%0d first=%0d trimmed=%0d kept=%0d keyed=%0d cleared=%0d",
               o1.id, o2.id, o1.pre, o2.pre, o1.down, o2.down,
               sv_cmuf_owner::g_down, o1.events.name, o1.events.count(),
               filled, first, trimmed, kept, keyed, cleared);
  end
endmodule
