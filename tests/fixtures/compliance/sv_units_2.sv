// fsim: top=top_c1 top=top_c2 top=top_c4 top=m45_sv_upward_subroutine_call top=top_c5 top=top_c6 top=top_c9 top=top_c12 top=sv_class_instance_type_parameter_actual top=sv_class_member_update_forms top=sv_class_name_type_actual_20261125 top=top_c16 top=sv_class_override_specialization_arms top=sv_class_param_default_unreferenced_dispatch top=top_c18 top=top_c20 top=top_c22 top=top_c24 top=top_c27 top=sv_class_scope_typedef_specialization_actual
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== m45_sv_selected_foreach_collections ====
// IEEE 1800-2023 12.7.3, 7.8, 7.9.4, 7.9.5, 20.7: a foreach over a collection
// selected through a class handle (`from.pred`, `h.m`) iterates it by its
// type: an associative dimension with first()/next() and a loop variable of
// its index type (a class handle, a string through a typedef), any other
// dimension from $left to $right (F-K-SV35/SV41: the parser took every
// selected collection for a bounded one: SVQUERY-003 and HIR-001 'k.id').
// Values verified on Vivado xsim 2025.2.1.
class node;
  int id;
  bit succ[node];
  bit pred[node];
  function new(int i); id = i; endfunction
  function void link(node from);
    pred = from.pred;
    foreach (from.pred[p]) p.succ[this] = 1;
  endfunction
endclass
typedef int by_name_t[string];
class holder;
  int m[node];
  by_name_t names;
  int grid[2][string];
  int q[$];
  int fixed[3:1];
  int none[];
endclass
module top_c1;
  int failures;
  string seen;
  initial begin
    static node a = new(1), b = new(2), c = new(3);
    static holder h = new;
    b.pred[a] = 1;
    c.link(b);
    if (c.pred.num() != 1 || a.succ.num() != 1) failures++;
    h.m[a] = 5; h.m[c] = 6;
    h.names["p"] = 1; h.names["r"] = 2; h.names["t"] = 3;
    h.grid[0]["x"] = 7; h.grid[1]["y"] = 8;
    h.q = '{4, 5};
    h.fixed = '{30, 20, 10};
    foreach (h.m[k]) seen = {seen, $sformatf("m%0d=%0d ", k.id, h.m[k])};
    foreach (h.names[s]) begin
      if (s == "p") continue;
      if (s == "t") break;
      seen = {seen, "n", s, "=", $sformatf("%0d ", h.names[s])};
    end
    foreach (h.grid[i, s])
      seen = {seen, $sformatf("g%0d", i), s, $sformatf("=%0d ", h.grid[i][s])};
    foreach (h.q[i]) seen = {seen, $sformatf("q%0d=%0d ", i, h.q[i])};
    foreach (h.fixed[i]) seen = {seen, $sformatf("f%0d=%0d ", i, h.fixed[i])};
    foreach (h.none[i]) seen = {seen, "none "};
    if (seen != "m1=5 m3=6 nr=2 g0x=7 g1y=8 q0=4 q1=5 f3=30 f2=20 f1=10 ")
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d seen '%s'", failures, seen);
  end
endmodule


// ==== m45_sv_type_operator_handle ====
// IEEE 1800-2023 6.23: an object declared `type(h)` with h a class handle
// is a handle of h's class, so its members are selected through it
// (F-K-SV64: the class resolver did not follow the type operator, and
// `self.k` was left unlowered). Vivado xsim 2025.2.1 prints PASS for the
// module's alias_n and stops with SIGSEGV on the method-local type(next),
// so that value is the LRM's.
class Node;
  int k = 7;
  Node next;
  function int follow();
    var type(next) self;
    self = this;
    return self.k;
  endfunction
endclass
module top_c2;
  Node n = new;
  var type(n) alias_n;
  initial begin
    alias_n = n;
    if (n.follow() == 7 && alias_n.k == 7) $display("PASS");
    else $display("FAIL %0d %0d", n.follow(), alias_n.k);
  end
endmodule


// ==== m45_sv_type_this ====
// IEEE 1800-2023 6.23, 8.11, 8.25: in a non-static method, type(this) is the
// class handle type of the enclosing class's specialization: Box #(8) and
// Box #() (W = 4) each see their own W through it, a class without
// parameters its one class, and a method inherited from Box keeps Box's
// specialization in a derived object (F-K-SV58, owner Q-m45-24/26). Vivado
// xsim 2025.2.1 stops with SIGSEGV on type(this), so the values are the
// LRM's.
class Box_c3 #(int W = 4, type T = bit);
  bit [W-1:0] v;
  T flag;
  function int width();
    var type(this) self = this;
    return $bits(self.v) * 10 + $bits(self.flag);
  endfunction
  function bit same(Box_c3 #(W, T) other);
    var type(this) mine;
    mine = other;
    return mine == other;
  endfunction
endclass
class Wide extends Box_c3 #(16, logic [1:0]);
endclass
class Plain;
  int k = 7;
  function int get();
    var type(this) self;
    self = this;
    return self.k;
  endfunction
endclass
module top_c4;
  int failures;
  Box_c3 #(8) b = new;
  Box_c3 #() d = new;
  Wide w = new;
  Plain p = new;
  initial begin
    if (b.width() != 81) failures++;
    if (d.width() != 41) failures++;
    if (w.width() != 162) failures++;
    if (!b.same(b)) failures++;
    if (p.get() != 7) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== m45_sv_upward_subroutine_call ====
// IEEE 1800-2023 23.8, 13.4.1, 13.3, 7.2: a subroutine name declared in no
// scope of the calling module names the subroutine of the nearest enclosing
// instance whose module declares it, and the call runs on that instance:
// `base()` reads the parent's `offset` (each parent instance its own), a
// member is selected from an upward function's structure result
// (`pair().hi`), an upward task sets the parent's variable, and a function
// two levels up (`top_scale()`) is found past a parent that does not
// declare it. Values from the LRM. Vivado xsim 2025.2.1 agrees on the task
// and on `top_scale`, but its upward function calls read the parent's
// variables as 0 (b1=1 h1=100, b2=1 h2=100), though the parent's own call of
// `base()` reads them (22): the LRM runs the subroutine in the instance the
// search finds (23.8).
typedef struct { int lo; int hi; } usc_pair_t;
module usc_leaf (output int r_base, output int r_hi, output int r_top);
  initial begin
    #1;
    r_base = base() + 1;
    r_hi = pair().hi;
    r_top = top_scale(3);
    bump();
  end
endmodule
module usc_mid #(parameter int OFFSET = 0) (output int r_base, output int r_hi,
    output int r_top, output int bumps);
  int offset = OFFSET;
  function int base(); return offset * 10; endfunction
  function usc_pair_t pair(); pair.lo = offset; pair.hi = offset + 100; endfunction
  task bump(); bumps++; endtask
  usc_leaf leaf (r_base, r_hi, r_top);
endmodule
module m45_sv_upward_subroutine_call;
  function int top_scale(int v); return v * 7; endfunction
  int b1, h1, t1, n1, b2, h2, t2, n2;
  usc_mid #(.OFFSET(2)) m1 (b1, h1, t1, n1);
  usc_mid #(.OFFSET(5)) m2 (b2, h2, t2, n2);
  initial begin
    #2;
    if (b1 == 21 && h1 == 102 && t1 == 21 && n1 == 1
        && b2 == 51 && h2 == 105 && t2 == 21 && n2 == 1)
      $display("PASS");
    else
      $display("FAIL b1=%0d h1=%0d t1=%0d n1=%0d b2=%0d h2=%0d t2=%0d n2=%0d",
        b1, h1, t1, n1, b2, h2, t2, n2);
  end
endmodule


// ==== sv_array_query_class_handles_batch57 ====
class query_item;
  int value;
  function new(int initial_value);
    value = initial_value;
  endfunction
endclass
class query_owner;
  query_item items[2:3][5:3];
  function new();
    for (int i = 2; i <= 3; i++)
      for (int j = 5; j >= 3; j--)
        items[i][j] = new(10*i+j);
  endfunction
  task check();
    int visits;
    query_item selected;
    visits = 0;
    if ($dimensions(items) != 2 || $unpacked_dimensions(items) != 2
        || $left(items, 1) != 2 || $right(items, 1) != 3
        || $left(items, 2) != 5 || $right(items, 2) != 3
        || $increment(items, 1) != -1 || $increment(items, 2) != 1)
      $fatal(1, "class handle array bounds");
    foreach (items[i,j]) begin
      selected = items[i][j];
      if (selected.value != 10*i+j)
        $fatal(1, "foreach class handle array value");
      visits++;
    end
    if (visits != 6) $fatal(1, "foreach class handle array count");
  endtask
endclass
module top_c5;
  query_owner owner;
  query_item plain[3:1];
  int dimension;
  initial begin
    owner = new;
    owner.check();
    if ($dimensions(plain) != 1 || $unpacked_dimensions(plain) != 1
        || $left(plain) != 3 || $right(plain) != 1)
      $fatal(1, "unpacked handle dimension gained a packed dimension");
    dimension = 2;
    if ($left(plain, dimension) !== 32'bx)
      $fatal(1, "invalid handle array dimension did not return unknown");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_array_query_typedef_dimensions_batch57 ====
localparam QUERY_A = 2;
localparam QUERY_B = 4;
typedef logic [QUERY_A-1:0] query_element_t;
typedef query_element_t query_port_t[QUERY_B];
module query_scope_leaf(input query_port_t value);
  localparam QUERY_A = 5;
  localparam QUERY_B = 10;
  initial begin
    if ($size(value, 1) != 4 || $size(value, 2) != 2)
      $fatal(1, "typedef query used the port consumer scope");
  end
endmodule
module top_c6;
  query_port_t port_value;
  query_scope_leaf leaf(port_value);
  typedef logic [31:0] inner_t[3];
  typedef inner_t middle_t[5][2];
  middle_t nested[7];
  logic [5:3][0:1] packed_value;
  typedef logic [7:0] byte_t;
  typedef byte_t table_t[5:55];
  integer dimension;
  integer l, r, n;
  task automatic query(input integer d, output integer left_bound,
                       right_bound, size_value);
    left_bound = $left(table_t, d);
    right_bound = $right(table_t, d);
    size_value = $size(table_t, d);
  endtask
  initial begin
    if ($unpacked_dimensions(nested) != 4 || $dimensions(nested) != 5
        || $size(nested, 1) != 7 || $size(nested, 2) != 5
        || $size(nested, 3) != 2 || $size(nested, 4) != 3
        || $size(nested, 5) != 32)
      $fatal(1, "nested typedef dimensions not outermost first");
    if ($dimensions(packed_value) != 2
        || $left(packed_value, 1) != 5 || $right(packed_value, 1) != 3
        || $left(packed_value, 2) != 0 || $right(packed_value, 2) != 1)
      $fatal(1, "packed dimensions were flattened");
    for (dimension = 0; dimension <= 3; dimension = dimension + 1) begin
      query(dimension, l, r, n);
      if (dimension == 1) begin
        if (l != 5 || r != 55 || n != 51
            || $low(table_t, dimension) != 5
            || $high(table_t, dimension) != 55
            || $increment(table_t, dimension) != -1)
          $fatal(1, "dynamic unpacked dimension query");
      end else if (dimension == 2) begin
        if (l != 7 || r != 0 || n != 8
            || $increment(table_t, dimension) != 1)
          $fatal(1, "dynamic packed dimension query");
      end else if (l !== 32'bx || r !== 32'bx || n !== 32'bx)
        $fatal(1, "out-of-range dimension did not return unknown");
    end
    dimension = 'x;
    query(dimension, l, r, n);
    if (l !== 32'bx || r !== 32'bx || n !== 32'bx)
      $fatal(1, "unknown dimension did not return unknown");
    #1;
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_class_cast_specialization ====
// IEEE 1800-2023 8.16, 8.25: each specialization of a parameterized class
// is a distinct type, so $cast of a box#(4) object to a box#(7) or to the
// default specialization box#(1) fails and leaves the destination
// unchanged, while $cast to box#(4), to a typedef of it and to the common
// base succeeds. The module casts in its own process, probe::check in a
// class method the module calls, and post_randomize in the class method
// executor.
class base_c7;
endclass

class box_c8 #(int P = 1) extends base_c7;
  function int value();
    return P;
  endfunction
endclass

typedef box_c8 #(4) box4;

class probe;
  rand bit [1:0] x;
  int results;
  function int check(base_c7 b);
    box_c8 #(7) b7;
    box_c8 #(4) b4;
    box4 t4;
    box_c8 d;
    int r;
    r = $cast(b7, b) * 1000 + $cast(b4, b) * 100 + $cast(t4, b) * 10
        + $cast(d, b);
    if (b7 != null || d != null || b4 == null || t4 == null
        || b4.value() != 4)
      r = -1;
    return r;
  endfunction
  function void post_randomize();
    box_c8 #(4) made;
    made = new;
    results = check(made);
  endfunction
endclass

module top_c9;
  base_c7 b;
  box_c8 #(4) b4;
  box_c8 #(7) b7;
  box_c8 d;
  probe p;
  int failures;
  int a7;
  int a4;
  int ad;
  initial begin
    b4 = new;
    b = b4;
    b4 = null;
    a7 = $cast(b7, b);
    a4 = $cast(b4, b);
    ad = $cast(d, b);
    if (a7 != 0 || a4 != 1 || ad != 0 || b7 != null || d != null
        || b4 == null) begin
      $display("FAIL module %0d %0d %0d", a7, a4, ad);
      failures++;
    end
    p = new;
    if (p.check(b) != 110) begin
      $display("FAIL method %0d", p.check(b));
      failures++;
    end
    if (!p.randomize() || p.results != 110) begin
      $display("FAIL executor %0d", p.results);
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_handle_local_null ====
// IEEE 1800-2023 6.8 (Table 6-7), 8.4, 11.4.5, 13.3.2: a class handle
// variable declared without an initializer holds null, so comparing it with
// null gives a known 1 or 0. Method locals, block locals, locals of a
// specialization type and an unassigned output formal of a class type all
// start null, in post_randomize (the class method executor) and in a
// method the module calls.
class base_c10;
endclass

class box_c11 #(int P = 1) extends base_c10;
endclass

class R;
  rand bit [1:0] x;
  int r_eq, r_ne, r_rev, r_spec, r_block, r_out, r_if, r_new;

  function void fill(output base_c10 o);
  endfunction

  function void check();
    base_c10 b;
    box_c11 #(7) b7;
    base_c10 made;
    base_c10 o;
    r_eq = (b == null);
    r_ne = (b != null);
    r_rev = (null == b7);
    r_spec = (b7 == null);
    begin
      base_c10 inner;
      r_block = (inner == null);
    end
    o = new;
    fill(o);
    r_out = (o == null);
    if (b == null) r_if = 1;
    else r_if = 2;
    made = new;
    r_new = (made == null);
  endfunction

  function void post_randomize();
    check();
  endfunction
endclass

module top_c12;
  R r;
  int failures;

  task automatic expect_known(string where);
    if (r.r_eq !== 1 || r.r_ne !== 0 || r.r_rev !== 1 || r.r_spec !== 1
        || r.r_block !== 1 || r.r_out !== 1 || r.r_if !== 1
        || r.r_new !== 0) begin
      $display("FAIL %s %0d %0d %0d %0d %0d %0d %0d %0d", where, r.r_eq,
               r.r_ne, r.r_rev, r.r_spec, r.r_block, r.r_out, r.r_if,
               r.r_new);
      failures++;
    end
  endtask

  initial begin
    r = new;
    if (!r.randomize()) begin
      $display("FAIL randomize");
      failures++;
    end
    expect_known("post_randomize");
    r = new;
    r.check();
    expect_known("call");
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_instance_type_parameter_actual ====
// IEEE 1800-2023 8.25, 23.2.2, 6.20.3: a class type `C #(U)` declared in a
// module whose type parameter U is the actual names the specialization the
// instance binds U to; each instance constructs its own. Expected values
// from the LRM and Vivado xsim 2025.2.1.
class sv_citpa_box #(type T = int);
  T v;
  function new(); v = '1; endfunction
  function int width(); return $bits(v); endfunction
endclass

module sv_citpa_leaf #(type U = byte) (output int width, output longint value);
  sv_citpa_box #(U) c;
  initial begin
    c = new;
    width = c.width();
    value = c.v;
  end
endmodule

module sv_class_instance_type_parameter_actual;
  int w16, w8, w64;
  longint v16, v8, v64;
  sv_citpa_leaf #(shortint) u16 (w16, v16);
  sv_citpa_leaf u8 (w8, v8);
  sv_citpa_leaf #(bit [63:0]) u64 (w64, v64);
  initial begin
    static int failures = 0;
    #1;
    if (w16 != 16 || v16 != -1) begin
      failures++; $display("FAIL shortint w=%0d v=%0d", w16, v16);
    end
    if (w8 != 8 || v8 != -1) begin
      failures++; $display("FAIL byte w=%0d v=%0d", w8, v8);
    end
    if (w64 != 64 || v64 != -1) begin
      failures++; $display("FAIL bit[63:0] w=%0d v=%0d", w64, v64);
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_member_update_forms ====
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


// ==== sv_class_name_type_actual_20261125 ====
// IEEE 1800-2023 8.25, 23.10: a class name is a data type, so it can be the
// actual of a type parameter of a class (Box #(C)) or of a module
// (holder #(C)). The parameter then is that class type: `new` constructs
// it and its methods are those of the class named, distinct for C and D.
// Values checked on Vivado xsim 2025.2.1.
class C_c14;
  int v = 7;
  function int get();
    return v;
  endfunction
endclass

class D extends C_c14;
  function new();
    v = 11;
  endfunction
endclass

class Box_c13 #(type T = int);
  T item;
  function int peek();
    return item.get();
  endfunction
endclass

module sv_class_name_type_actual_holder #(type T = int) (output int got);
  T obj;
  initial begin
    obj = new;
    got = obj.get();
  end
endmodule

module sv_class_name_type_actual_20261125;
  Box_c13 #(C_c14) bc;
  Box_c13 #(D) bd;
  int hc;
  int hd;
  sv_class_name_type_actual_holder #(C_c14) holder_c (hc);
  sv_class_name_type_actual_holder #(.T(D)) holder_d (hd);
  initial begin
    bc = new;
    bc.item = new;
    bd = new;
    bd.item = new;
    #1;
    if (bc.peek() == 7 && bd.peek() == 11 && hc == 7 && hd == 11)
      $display("PASS");
    else
      $display("FAIL bc=%0d bd=%0d hc=%0d hd=%0d", bc.peek(), bd.peek(),
        hc, hd);
  end
endmodule


// ==== sv_class_named_four_state_defaults ====
// IEEE 1800-2023 6.8 (Table 6-7), 6.11, 6.18, 6.19, 8.25, 13.5: a variable
// declared without an initializer starts at X when its type is 4-state and
// at 0 (null for a chandle) when it is 2-state, whether the type is spelled
// directly or named. A typedef of logic (also through another typedef, from
// a package or in a class), a typedef of integer, an enumeration over logic
// and a class type parameter bound to a 4-state type are 4-state; the same
// over bit, and int, are 2-state. Class properties, method locals, block
// locals and unassigned output formals are checked, in post_randomize (the
// class method executor) and in a method the module calls.
package pk;
  typedef logic [3:0] pnib;
  typedef enum logic [1:0] {PA, PB} ple;
endpackage

typedef logic [3:0] nib;
typedef nib nib2;
typedef bit [3:0] bnib;
typedef integer intg;
typedef enum logic [1:0] {LA, LB} le;
typedef enum bit [1:0] {BA = 1, BB = 2} be;

class C_c15 #(type T = logic [3:0], type U = int);
  typedef logic [2:0] cl;
  rand bit [1:0] x;
  nib n;
  nib2 n2;
  bnib b;
  intg g;
  le e;
  be e2;
  T t;
  U u;
  cl c3;
  pk::pnib pn;
  pk::ple pe;
  int i;
  bit [3:0] bv;
  logic [3:0] lv;
  // Each failed check inside the class sets one bit.
  int bad;
  // Whether the locals of the parameter types are all X or all 0.
  int t_x, t_0, u_x, u_0;

  function void fill_nib(output nib o);
  endfunction

  function void fill_int(output int o);
  endfunction

  function void check();
    int li;
    bit [3:0] lb;
    be lbe;
    chandle lch;
    logic [3:0] ll;
    nib ln;
    nib2 ln2;
    le lle;
    intg lg;
    cl lc;
    T lt;
    U lu;
    nib on;
    int oi;
    bad = 0;
    if (li !== 0) bad |= 1 << 0;
    if (lb !== 4'b0000) bad |= 1 << 1;
    if (lbe !== 2'b00) bad |= 1 << 2;
    if (lch != null) bad |= 1 << 3;
    if (ll !== 4'bxxxx) bad |= 1 << 4;
    if (ln !== 4'bxxxx) bad |= 1 << 5;
    if (ln2 !== 4'bxxxx) bad |= 1 << 6;
    if (lle !== 2'bxx) bad |= 1 << 7;
    if (lg !== 32'hxxxx_xxxx) bad |= 1 << 8;
    if (lc !== 3'bxxx) bad |= 1 << 9;
    begin
      int bi;
      nib bn;
      if (bi !== 0) bad |= 1 << 10;
      if (bn !== 4'bxxxx) bad |= 1 << 11;
    end
    on = 4'b0101;
    fill_nib(on);
    if (on !== 4'bxxxx) bad |= 1 << 12;
    oi = 5;
    fill_int(oi);
    if (oi !== 0) bad |= 1 << 13;
    // The properties as the class sees them.
    if (n !== 4'bxxxx || n2 !== 4'bxxxx || g !== 32'hxxxx_xxxx
        || e !== 2'bxx || c3 !== 3'bxxx || pn !== 4'bxxxx || pe !== 2'bxx
        || lv !== 4'bxxxx) bad |= 1 << 14;
    if (b !== 4'b0000 || e2 !== 2'b00 || i !== 0 || bv !== 4'b0000)
      bad |= 1 << 15;
    // T is logic [3:0], nib or bit [3:0]; U is int, le or be.
    t_x = lt === 4'bxxxx;
    t_0 = lt === 4'b0000;
    u_x = lu === 2'bxx;
    u_0 = lu === 0;
  endfunction

  function void post_randomize();
    check();
  endfunction
endclass

module top_c16;
  C_c15 c_default;
  C_c15 #(nib, le) c_named;
  C_c15 #(bit [3:0], be) c_two;
  int failures;

  task automatic expect_properties;
    if (c_default.n !== 4'bxxxx || c_default.n2 !== 4'bxxxx
        || c_default.g !== 32'hxxxx_xxxx || c_default.e !== 2'bxx
        || c_default.c3 !== 3'bxxx || c_default.pn !== 4'bxxxx
        || c_default.pe !== 2'bxx || c_default.lv !== 4'bxxxx) begin
      $display("FAIL 4-state properties %b %b %b %b %b %b %b %b",
               c_default.n, c_default.n2, c_default.g, c_default.e,
               c_default.c3, c_default.pn, c_default.pe, c_default.lv);
      failures++;
    end
    if (c_default.b !== 4'b0000 || c_default.e2 !== 2'b00
        || c_default.i !== 0 || c_default.bv !== 4'b0000) begin
      $display("FAIL 2-state properties %b %b %0d %b", c_default.b,
               c_default.e2, c_default.i, c_default.bv);
      failures++;
    end
    if (c_default.t !== 4'bxxxx || c_default.u !== 0
        || c_named.t !== 4'bxxxx || c_named.u !== 2'bxx
        || c_two.t !== 4'b0000 || c_two.u !== 2'b00) begin
      $display("FAIL parameter properties %b %0d %b %b %b %b", c_default.t,
               c_default.u, c_named.t, c_named.u, c_two.t, c_two.u);
      failures++;
    end
  endtask

  task automatic expect_locals(string where);
    if (c_default.bad != 0 || c_named.bad != 0 || c_two.bad != 0) begin
      $display("FAIL %s locals %b %b %b", where, c_default.bad,
               c_named.bad, c_two.bad);
      failures++;
    end
    if (c_default.t_x !== 1 || c_default.u_0 !== 1 || c_named.t_x !== 1
        || c_named.u_x !== 1 || c_two.t_0 !== 1 || c_two.u_0 !== 1) begin
      $display("FAIL %s parameter locals %0d %0d %0d %0d %0d %0d", where,
               c_default.t_x, c_default.u_0, c_named.t_x, c_named.u_x,
               c_two.t_0, c_two.u_0);
      failures++;
    end
  endtask

  initial begin
    c_default = new;
    c_named = new;
    c_two = new;
    expect_properties();
    if (!c_default.randomize() || !c_named.randomize()
        || !c_two.randomize()) begin
      $display("FAIL randomize");
      failures++;
    end
    expect_locals("post_randomize");
    c_default = new;
    c_named = new;
    c_two = new;
    c_default.check();
    c_named.check();
    c_two.check();
    expect_locals("call");
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_override_specialization_arms ====
// IEEE 1800-2017 8.20, 8.25: a virtual call through a handle of one class
// specialization dispatches only to overrides of classes derived from that
// specialization. sv_cosa_string_pool #(T) derives from
// sv_cosa_pool #(string, T), never from sv_cosa_pool #(int, int); its
// override of get, whose body indexes with a string, is no arm of a call
// through an sv_cosa_pool #(int, int) handle.
// Expected values from the LRM and Vivado xsim 2025.2.1.
class sv_cosa_pool #(type K = int, type T = int);
  T pool[K];
  virtual function T get(K key);
    if (!pool.exists(key)) pool[key] = 9;
    return pool[key];
  endfunction
endclass

class sv_cosa_string_pool #(type T = int) extends sv_cosa_pool #(string, T);
  virtual function T get(string key);
    if (!pool.exists(key)) pool[key] = 4;
    return pool[key] + key.len();
  endfunction
endclass

module sv_class_override_specialization_arms;
  initial begin
    static sv_cosa_pool #(int, int) p = new;
    static sv_cosa_string_pool #(int) s = new;
    static sv_cosa_pool #(string, int) b = s;
    int got, via_base;
    got = p.get(3);
    via_base = b.get("ab");
    if (got == 9 && p.pool.num() == 1 && via_base == 6)
      $display("PASS");
    else
      $display("FAIL got=%0d num=%0d via_base=%0d", got, p.pool.num(), via_base);
  end
endmodule


// ==== sv_class_param_default_unreferenced_dispatch ====
// IEEE 1800-2023 8.25, 8.25.1, 8.20: a parameterized class is a type only
// through a specialization the design names; imp_b is named only as
// imp_b#(int, sv_cpdu_sb) and imp_b#(int, sv_cpdu_sb2), never bare, so its
// default specialization (IMP = int, where `m_imp.write_b(t)` names no
// method) does not exist. A virtual write called through the base class
// handle runs each object's own specialization: total=3 and 40. Expected
// values from the LRM and Vivado xsim 2025.2.1.
class sv_cpdu_sb;
  int total;
  function void write_b(int t);
    total += t;
  endfunction
endclass

class sv_cpdu_sb2;
  int total;
  function void write_b(int t);
    total += 10 * t;
  endfunction
endclass

virtual class sv_cpdu_base_if #(type T = int);
  pure virtual function void write(T t);
endclass

class sv_cpdu_imp_b #(type T = int, type IMP = int) extends sv_cpdu_base_if #(T);
  IMP m_imp;
  function new(IMP imp);
    m_imp = imp;
  endfunction
  virtual function void write(input T t);
    m_imp.write_b(t);
  endfunction
endclass

module sv_class_param_default_unreferenced_dispatch;
  initial begin
    static sv_cpdu_sb s = new;
    static sv_cpdu_sb2 s2 = new;
    static sv_cpdu_imp_b #(int, sv_cpdu_sb) i = new(s);
    static sv_cpdu_imp_b #(int, sv_cpdu_sb2) i2 = new(s2);
    sv_cpdu_base_if #(int) b;
    b = i;
    b.write(3);
    b = i2;
    b.write(4);
    if (s.total == 3 && s2.total == 40)
      $display("PASS");
    else
      $display("FAIL total=%0d %0d", s.total, s2.total);
  end
endmodule


// ==== sv_class_parameter_actual_domain ====
// IEEE 1800-2023 6.20.2, 6.24.1, 8.25: a class value parameter with a
// declared type takes its actual converted to that type. An int formal is
// 2-state, so a 4-state actual 4'b1x0z reads as 8 (x and z bits become 0)
// and W * 2 is 16; a logic [3:0] formal keeps the x and z bits; a
// parameter without a type keeps the actual's type and value. Expected
// values follow from the LRM; not verified on a commercial simulator.
class C_c17 #(int W = 1, logic [3:0] L = 4'd0, parameter P = 0);
  function int doubled(); return W * 2; endfunction
  function int width_value(); return W; endfunction
  function logic [3:0] logic_value(); return L; endfunction
  function logic [3:0] untyped_value(); return P; endfunction
endclass

module top_c18;
  localparam logic [3:0] N = 4'b1x0z;
  C_c17 #(N, N, N) c;
  initial begin
    c = new;
    if (c.width_value() === 8 && c.doubled() === 16
        && c.logic_value() === 4'b1x0z && c.untyped_value() === 4'b1x0z)
      $display("PASS");
    else
      $display("FAIL %0d %0d %b %b", c.width_value(), c.doubled(),
        c.logic_value(), c.untyped_value());
  end
endmodule


// ==== sv_class_parameter_default_class_type ====
// IEEE 1800-2023 8.25, 8.25.1, 8.13: a class type parameter whose default is
// a specialization of a parameterized class (`type V = W#(byte)`), in a
// package and in the compilation unit. The default specialization and an
// explicit one each have their own V: its methods, its typedef V::t, and a
// base class named by the parameter (`extends P`). Values from the LRM and
// Vivado xsim 2025.2.1.
package p_c19;
  class W #(type T = int);
    T x;
    function int width();
      return $bits(x);
    endfunction
  endclass
  class C #(type V = W#(byte));
    V v;
    function new();
      v = new;
    endfunction
    function int get();
      return v.width();
    endfunction
  endclass
  typedef C #(W#(shortint)) short_c;
endpackage

class UW #(type T = int);
  T x;
  typedef T t;
  function int width();
    return $bits(x);
  endfunction
endclass

class UB #(type T = int);
  T y;
  function int bw();
    return $bits(y);
  endfunction
endclass

class UC #(type V = UW#(byte));
  V v;
  V::t z;
  function new();
    v = new;
  endfunction
  function int get();
    return v.width() * 100 + $bits(z);
  endfunction
endclass

class UD #(type P = UB#(shortint)) extends P;
endclass

module top_c20;
  initial begin
    static int failures = 0;
    static p_c19::C pc = new;
    static p_c19::short_c pd = new;
    static UC uc = new;
    static UC #(UW#(shortint)) ud = new;
    static UD ue = new;
    static UD #(UB#(longint)) uf = new;
    if (pc.get() != 8 || pd.get() != 16) begin
      $display("FAIL package %0d %0d", pc.get(), pd.get());
      failures++;
    end
    if (uc.get() != 808 || ud.get() != 1616) begin
      $display("FAIL unit %0d %0d", uc.get(), ud.get());
      failures++;
    end
    if (ue.bw() != 16 || uf.bw() != 64) begin
      $display("FAIL base %0d %0d", ue.bw(), uf.bw());
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_property_assignment_extension ====
// IEEE 1800-2023 10.7, 11.8.2: a value narrower than the class property it
// is assigned to extends by its own signedness, not by the property's. An
// unsigned 1'b1, bit or logic [3:0] value zero-extends into a signed int or
// byte property; a signed 4'sb1000 sign-extends. The assignments run in a
// class method the module calls, in post_randomize (the class method
// executor), from the module through a handle, and on a static property.
class C_c21;
  rand bit x;
  int p1, p2, p3, p4;
  byte b1;
  static int s1;

  function void set();
    bit one;
    logic [3:0] s;
    one = 1;
    s = 4'b1000;
    p1 = 1'b1;
    p2 = one;
    p3 = 4'sb1000;
    p4 = s;
    b1 = 1'b1;
    s1 = s;
  endfunction

  function void post_randomize();
    set();
  endfunction
endclass

module top_c22;
  C_c21 c;
  int failures;

  task automatic expect_values(string where);
    if (c.p1 != 1 || c.p2 != 1 || c.p3 != -8 || c.p4 != 8 || c.b1 != 1
        || C_c21::s1 != 8) begin
      $display("FAIL %s %0d %0d %0d %0d %0d %0d", where, c.p1, c.p2, c.p3,
               c.p4, c.b1, C_c21::s1);
      failures++;
    end
  endtask

  initial begin
    c = new;
    if (!c.randomize()) begin
      $display("FAIL randomize");
      failures++;
    end
    expect_values("post_randomize");
    c = new;
    C_c21::s1 = 0;
    c.set();
    expect_values("call");
    c.p1 = 1'b1;
    c.p3 = 4'sb1000;
    C_c21::s1 = 1'b1;
    if (c.p1 != 1 || c.p3 != -8 || C_c21::s1 != 1) begin
      $display("FAIL module %0d %0d %0d", c.p1, c.p3, C_c21::s1);
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_scope_packed_type_parameter_typedef ====
// IEEE 1800-2023 8.25.1, 7.4.1: `V::arr_t` through a module type parameter
// V bound to a specialization of E #(type U) names E's typedef `U [2:0]`
// with U as the actual binds it: three logic [3:0] elements in u (12
// bits), three logic [4:0] in v (15 bits) and three bits in w, the default
// E #(bit) (3 bits).
class E #(type U = bit);
  typedef U [2:0] arr_t;
endclass

module m_c23 #(type V = E #(bit), int WANT = 3);
  V::arr_t a;
  bit ok;
  initial ok = $bits(a) == WANT;
endmodule

module top_c24;
  m_c23 #(E #(logic [3:0]), 12) u();
  m_c23 #(.V(E #(logic [4:0])), .WANT(15)) v();
  m_c23 w();
  initial begin
    #1;
    if (u.ok && v.ok && w.ok) $display("PASS");
    else $display("FAIL %b%b%b", u.ok, v.ok, w.ok);
  end
endmodule


// ==== sv_class_scope_type_parameter_typedef ====
// IEEE 1800-2023 8.25.1: `X::T` through a module type parameter X bound to a
// specialization of a parameterized class names that specialization's
// typedef, so T is the class's type parameter as the actual binds it: byte
// in u1, shortint in u2, and the default bit in u3, for a module signal and
// for a variable of a procedural block.
class C_c25 #(type U = bit);
  typedef U T;
endclass

module m_c26 #(type X = C_c25, int WANT = 1);
  X::T y;
  bit ok;
  initial begin
    X::T z;
    ok = $bits(y) == WANT && $bits(z) == WANT;
  end
endmodule

module top_c27;
  m_c26 #(C_c25 #(byte), 8) u1();
  m_c26 #(C_c25 #(shortint), 16) u2();
  m_c26 u3();
  initial begin
    #1;
    if (u1.ok && u2.ok && u3.ok) $display("PASS");
    else $display("FAIL %b%b%b", u1.ok, u2.ok, u3.ok);
  end
endmodule


// ==== sv_class_scope_typedef_specialization_actual ====
// IEEE 1800-2023 8.23, 8.25.1: a type actual `WS#(byte)::t` selects the
// typedef t of the specialization WS#(byte), so `F #(WS#(byte)::t)` binds
// U to byte; `WS#(longint)::tt` (`typedef t tt; typedef T t;`) binds it to
// longint (6.18). Expected values from the LRM and Vivado xsim 2025.2.1.
class sv_cstsa_ws #(type T = int);
  typedef T t;
  typedef t tt;
endclass

class sv_cstsa_f #(type U = int);
  U u;
  function new(); u = '1; endfunction
  function int width(); return $bits(u); endfunction
endclass

module sv_class_scope_typedef_specialization_actual;
  initial begin
    static int failures = 0;
    static sv_cstsa_f #(sv_cstsa_ws#(byte)::t) f = new;
    static sv_cstsa_f #(sv_cstsa_ws#(longint)::tt) g = new;
    if (f.width() != 8 || f.u != -1) begin
      failures++; $display("FAIL f w=%0d u=%0d", f.width(), f.u);
    end
    if (g.width() != 64 || g.u != -1) begin
      failures++; $display("FAIL g w=%0d u=%0d", g.width(), g.u);
    end
    if (failures == 0) $display("PASS");
  end
endmodule
