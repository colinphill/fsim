// fsim: top=top_c4 top=sv_class_scoped_own_type_parameter top=top_c6 top=top_c8 top=top_c11 top=top_c15 top=top_c17 top=top_c18 top=top_c22 top=top_c26 top=top_c28 top=sv_class_static_vif_member_specialization top=top_c30 top=sv_class_type_parameter_struct_member_select top=sv_class_type_parameter_typedef_chain top=sv_class_typedef_packed_over_named_actual top=sv_class_typedef_through_specialization top=sv_class_typedef_through_type_parameter_20261125 top=top_c35 top=sv_dependent_type_actual_20261125
// SPDX-License-Identifier: Apache-2.0
// Topic file: 20 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_class_scope_value_parameter_typedef ====
// IEEE 1800-2023 8.25.1, 6.18: `T::word_t` through a module type parameter
// T bound to a specialization of the value-parameterized class C #(W) names
// that specialization's typedef `logic [W-1:0]`: 12 bits for C #(12), 8 for
// the default C #(8) and 3 for C #(3), for a module signal and for a
// variable of a procedural block, and for a class property through a local
// type parameter.
class C_c1 #(int W = 4);
  typedef logic [W-1:0] word_t;
endclass

class P_c2 #(type T = C_c1 #(4));
  localparam type w_t = T::word_t;
  w_t x;
endclass

module m_c3 #(type T = C_c1 #(8), int WANT = 8);
  T::word_t y;
  bit ok;
  initial begin
    T::word_t z;
    z = '1;
    ok = $bits(y) == WANT && $bits(z) == WANT
      && z == {WANT{1'b1}};
  end
endmodule

module top_c4;
  m_c3 #(C_c1 #(12), 12) u();
  m_c3 w();
  m_c3 #(.T(C_c1 #(3)), .WANT(3)) v();
  P_c2 #(C_c1 #(16)) p = new;
  initial begin
    #1;
    if (u.ok && w.ok && v.ok && $bits(p.x) == 16) $display("PASS");
    else $display("FAIL %b%b%b %0d", u.ok, w.ok, v.ok, $bits(p.x));
  end
endmodule


// ==== sv_class_scoped_own_type_parameter ====
// IEEE 1800-2023 8.25.1: in a parameterized class and in its out-of-block
// declarations (8.24), `C::T` with the unadorned class name refers to the
// class's own parameter T as though named inside the class; no
// specialization is implied. In Box#(string), Box#(Box::T) is therefore
// Box#(string): create returns one and peer holds one. In Box#(int) it is
// Box#(int).
class Box #(type T = int);
  T value;
  Box#(Box::T) peer;
  extern static function Box#(T) create(T value);
endclass

function Box#(Box::T) Box::create(T value);
  Box #(T) made = new();
  made.value = value;
  return made;
endfunction

module sv_class_scoped_own_type_parameter;
  initial begin
    Box #(string) text;
    Box #(int) number;
    text = Box#(string)::create("one");
    text.peer = Box#(string)::create("two");
    number = Box#(int)::create(42);
    number.peer = Box#(int)::create(-5);
    if (text.value == "one" && text.peer.value == "two"
        && number.value == 42 && number.peer.value == -5)
      $display("PASS");
    else
      $display("FAIL text=%s peer=%s number=%0d peer=%0d", text.value,
        text.peer.value, number.value, number.peer.value);
  end
endmodule


// ==== sv_class_scoped_specialization_type_actual_20261126 ====
// IEEE 1800-2023 8.25, 8.25.1, 8.13: a class type parameter whose default is
// a specialization of a parameterized class (`type V = W#(byte)`), in a
// package and in the compilation unit. The default specialization and an
// explicit one each have their own V: its methods, its typedef V::t, and a
// base class named by the parameter (`extends P`). The explicit actual
// `p::W#(shortint)` is a class type named through its package with its own
// actuals (A.2.2.1 class_type), a data type actual (A.2.4). Values from the
// LRM and Vivado xsim 2025.2.1.
package p_c5;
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

module top_c6;
  initial begin
    static int failures = 0;
    static p_c5::C pc = new;
    static p_c5::C #(p_c5::W#(shortint)) pd = new;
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


// ==== sv_class_specialization_registry ====
// IEEE 1800-2023 8.7, 8.16, 8.25, 8.25.1, 7.8, 7.10: static methods that make
// and register one object per specialization, the pattern of UVM's
// uvm_callbacks#(T,CB)::get(), run in the class method executor
// (post_randomize). A bare `new` constructs the class type of its target in
// the target's specialization, and `C#(7)::new` the specialization it names
// (8.7, 8.8, 8.25); $cast writes a static property, and a handle of another
// specialization of a class does not convert (8.16, 8.25); static
// associative arrays and queues of handles take elements through the class
// scope, and an object's queue through a handle read from one (7.8, 7.10);
// a static void function called as a statement through a typedef, through
// the class name or unqualified runs in the caller's specialization or the
// base class that declares it (8.25.1, 13.4.1); `void'(f())` discards a
// result (6.24.1).
class tid #(int P = 1);
  static tid #(P) m_inst;
  static int made;
  function int p();
    return P;
  endfunction
  static function tid #(P) get();
    if (m_inst == null) begin
      m_inst = new;
      made++;
    end
    return m_inst;
  endfunction
endclass

class reg_base;
  static reg_base by_object[reg_base];
  static reg_base by_name[string];
  static reg_base order[$];
  static int initialized;
  reg_base children[$];
  virtual function int p();
    return 0;
  endfunction
  static function void m_initialize();
    initialized++;
  endfunction
endclass

class reg_cb #(int P = 1) extends reg_base;
  typedef reg_cb #(P) this_type;
  typedef reg_base super_type;
  static this_type m_inst;
  static reg_base m_base;
  static tid #(P) m_id;
  static string m_name;
  virtual function int p();
    return P;
  endfunction
  static function void note(string name);
    m_name = name;
  endfunction
  static function this_type get();
    if (m_inst == null) begin
      super_type::m_initialize();
      reg_base::m_initialize();
      m_initialize();
      void'(tid #(P)::get());
      m_id = tid #(P)::get();
      m_inst = new;
      $cast(m_base, m_inst);
      reg_base::by_object[m_inst] = m_base;
      reg_base::order.push_back(m_inst);
      if (reg_base::order.size() > 1)
        reg_base::order[0].children.push_back(m_inst);
      if (P == 4)
        note("four");
      else
        note("seven");
      reg_base::by_name[m_name] = m_inst;
    end
    return m_inst;
  endfunction
endclass

class R_c7;
  rand bit [3:0] x;
  int failures;
  int calls;
  function void post_randomize();
    reg_cb #(4) a;
    reg_cb #(4) a2;
    reg_cb #(4) cast4;
    reg_cb #(7) b;
    reg_cb #(7) typed;
    reg_base found;
    calls++;
    if (calls != 1)
      return;
    a = reg_cb #(4)::get();
    a2 = reg_cb #(4)::get();
    b = reg_cb #(7)::get();
    if (a == null || b == null || a != a2 || a.p() != 4 || b.p() != 7)
      failures += 1;
    if (tid #(4)::made != 1 || tid #(7)::made != 1)
      failures += 2;
    if (reg_cb #(4)::m_id.p() != 4 || reg_cb #(7)::m_id.p() != 7)
      failures += 4;
    if (reg_base::initialized != 6)
      failures += 8;
    if (reg_base::order.size() != 2 || reg_base::order[0] != a
        || reg_base::order[1] != b)
      failures += 16;
    if (!reg_base::by_object.exists(a) || reg_base::by_object[b] != b
        || reg_base::by_object.num() != 2)
      failures += 32;
    if (reg_base::by_name["four"] != a || reg_base::by_name["seven"] != b)
      failures += 64;
    if (a.children.size() != 1 || a.children[0] != b)
      failures += 128;
    if (reg_cb #(4)::m_name != "four" || reg_cb #(7)::m_name != "seven")
      failures += 256;
    found = b;
    if ($cast(cast4, found) || cast4 != null)
      failures += 512;
    found = a;
    if (!$cast(cast4, found) || cast4 != a)
      failures += 1024;
    typed = reg_cb #(7)::new;
    if (typed.p() != 7)
      failures += 2048;
  endfunction
endclass

module top_c8;
  R_c7 r;
  int ok;
  initial begin
    r = new;
    ok = r.randomize();
    if (ok != 1)
      $display("FAIL randomize %0d", ok);
    else if (r.failures != 0)
      $display("FAIL checks %0d", r.failures);
    else
      $display("PASS");
  end
endmodule


// ==== sv_class_specialization_selection ====
// IEEE 1800-2023 8.25, 8.25.1, 6.22.1: a class selection names one
// specialization however it is written. `C#()::m` is the default
// specialization, so `C#()` and `C#(1)` share static storage (8.25.1). A
// built-in type actual and a typedef of the same specialization name one
// type, and so one set of statics: `pair#(4, byte)` and `typedef pair#(4,
// byte) p4b` (6.22.1, 8.25), each type keeping storage of its own. The
// module selects them through the lowered code and post_randomize through
// the class method executor.
class counter_c10 #(int P = 1);
  static int n;
endclass

class pair #(int P = 1, type T = int);
  static int n;
endclass

typedef pair #(4, int) p4i;
typedef pair #(4, byte) p4b;
typedef pair #(4, shortint) p4s;
typedef pair #(4, logic) p4l;
typedef pair #(4, bit) p4t;

class R_c9;
  rand bit [3:0] x;
  int calls;
  function void post_randomize();
    calls++;
    if (calls != 1)
      return;
    counter_c10 #()::n = counter_c10 #()::n + 100;
    pair #(4, int)::n = pair #(4, int)::n + 100;
    pair #(4, byte)::n = pair #(4, byte)::n + 100;
    pair #(4, shortint)::n = pair #(4, shortint)::n + 100;
    pair #(4, logic)::n = pair #(4, logic)::n + 100;
    pair #(4, bit)::n = pair #(4, bit)::n + 100;
  endfunction
endclass

module top_c11;
  R_c9 r;
  int ok, failures;
  initial begin
    counter_c10 #()::n = 5;
    p4i::n = 1;
    pair #(4, int)::n += 10;
    p4b::n = 2;
    pair #(4, byte)::n += 20;
    p4s::n = 3;
    pair #(4, shortint)::n += 30;
    p4l::n = 4;
    pair #(4, logic)::n += 40;
    p4t::n = 5;
    pair #(4, bit)::n += 50;
    r = new;
    ok = r.randomize();
    if (ok != 1) begin
      $display("FAIL randomize %0d", ok);
      failures++;
    end
    if (counter_c10 #(1)::n != 105 || counter_c10 #()::n != 105
        || counter_c10 #(2)::n != 0) begin
      $display("FAIL default %0d %0d", counter_c10 #(1)::n, counter_c10 #(2)::n);
      failures++;
    end
    // pair#(4) takes T's default, int: the specialization of pair#(4, int).
    if (p4i::n != 111 || pair #(4, int)::n != 111 || pair #(4)::n != 111) begin
      $display("FAIL int %0d %0d", p4i::n, pair #(4, int)::n);
      failures++;
    end
    if (p4b::n != 122 || pair #(4, byte)::n != 122) begin
      $display("FAIL byte %0d %0d", p4b::n, pair #(4, byte)::n);
      failures++;
    end
    if (p4s::n != 133 || pair #(4, shortint)::n != 133) begin
      $display("FAIL shortint %0d %0d", p4s::n, pair #(4, shortint)::n);
      failures++;
    end
    if (p4l::n != 144 || pair #(4, logic)::n != 144) begin
      $display("FAIL logic %0d %0d", p4l::n, pair #(4, logic)::n);
      failures++;
    end
    if (p4t::n != 155 || pair #(4, bit)::n != 155) begin
      $display("FAIL bit %0d %0d", p4t::n, pair #(4, bit)::n);
      failures++;
    end
    if (pair #(4, longint)::n != 0 || pair #(5, int)::n != 0) begin
      $display("FAIL separate %0d %0d", pair #(4, longint)::n,
        pair #(5, int)::n);
      failures++;
    end
    if (failures == 0)
      $display("PASS");
  end
endmodule


// ==== sv_class_static_container_initializers ====
// IEEE 1800-2023 8.9, 6.21: a static property's initializer runs before any
// procedure starts, and the class code it calls may write the static arrays,
// queues and associative arrays of its own class and of the classes of the
// packages it depends on, element by element or whole. Here the
// initializers write a string- and an integer-keyed associative array, a
// fixed array, a dynamic array and queues: reg_c's initializer its own
// class's containers and K's log, the package variable initializers K's
// log and reg_c's array, reg_q's initializer (package q imports p) K's log
// and its own queue, and the initializer of U (outside every package) its
// own associative array. Each of the three calls of K::hit counts once,
// in some startup order: the counts and the set of tags are checked, not
// the order.
package p_c13;
  class K;
    static int hits;
    static int log[$];
    static function int hit(int tag);
      hits++;
      log.push_back(tag);
      return hits;
    endfunction
  endclass
  class reg_c;
    static int m[string];
    static int k[int];
    static int a[4];
    static int d[];
    static int registered = add();
    static function int add();
      m["c"] = 1;
      k[3] = 30;
      a[1] = 5;
      d = new[2];
      d[1] = 7;
      return K::hit(1);
    endfunction
  endclass
  function automatic int set_k();
    reg_c::k[5] = 50;
    return 4;
  endfunction
  int pv = K::hit(2);
  int pk = set_k();
endpackage

package q_c14;
  import p_c13::*;
  class reg_q;
    static string names[$];
    static int registered = enroll();
    static function int enroll();
      names.push_back("q");
      return K::hit(3);
    endfunction
  endclass
endpackage

class U_c12;
  static int u[string];
  static int registered = init();
  static function int init();
    u["x"] = 9;
    return 1;
  endfunction
endclass

module top_c15;
  int failures;
  int tags[$];
  initial begin
    if (p_c13::K::hits != 3 || p_c13::K::log.size() != 3) begin
      $display("FAIL hits=%0d log=%0d", p_c13::K::hits, p_c13::K::log.size());
      failures++;
    end
    tags = p_c13::K::log;
    tags.sort();
    if (tags.size() != 3 || tags[0] != 1 || tags[1] != 2 || tags[2] != 3) begin
      $display("FAIL tags");
      failures++;
    end
    if (p_c13::reg_c::registered + p_c13::pv + q_c14::reg_q::registered != 6
        || p_c13::reg_c::registered < 1 || p_c13::pv < 1
        || q_c14::reg_q::registered < 1) begin
      $display("FAIL counts %0d %0d %0d", p_c13::reg_c::registered, p_c13::pv,
        q_c14::reg_q::registered);
      failures++;
    end
    if (p_c13::reg_c::m.num() != 1 || p_c13::reg_c::m["c"] != 1) begin
      $display("FAIL m");
      failures++;
    end
    if (p_c13::reg_c::k.num() != 2 || p_c13::reg_c::k[3] != 30
        || p_c13::reg_c::k[5] != 50 || p_c13::pk != 4) begin
      $display("FAIL k");
      failures++;
    end
    if (p_c13::reg_c::a[0] != 0 || p_c13::reg_c::a[1] != 5 || p_c13::reg_c::a[3] != 0) begin
      $display("FAIL a");
      failures++;
    end
    if (p_c13::reg_c::d.size() != 2 || p_c13::reg_c::d[0] != 0
        || p_c13::reg_c::d[1] != 7) begin
      $display("FAIL d");
      failures++;
    end
    if (q_c14::reg_q::names.size() != 1 || q_c14::reg_q::names[0] != "q") begin
      $display("FAIL names");
      failures++;
    end
    if (U_c12::registered != 1 || U_c12::u.num() != 1 || U_c12::u["x"] != 9) begin
      $display("FAIL u");
      failures++;
    end
    if (failures == 0)
      $display("PASS");
  end
endmodule


// ==== sv_class_static_container_specialization ====
// IEEE 1800-2023 7.8, 7.10, 8.9, 8.25.1: each specialization of a
// parameterized class has its own static associative arrays, queues and
// dynamic arrays. post_randomize writes and reads their elements and calls
// their methods in the class method executor, directly through a
// specialization (`store#(4)::m["z"] = 40;`, a typedef of one) and inside
// a static method of the specialization; the module reads the same storage
// in its own process and calls its container methods in statements, and
// the default specialization store#(1) stays empty.
class store #(int P = 1);
  static int m[string];
  static int q[$];
  static int d[];
  static int k[int];
  static function void put(string s);
    m[s] = P;
    q.push_back(P);
    k[P] = P * 10;
    d[1] = d[1] + P;
  endfunction
endclass

typedef store #(7) store7;

class R_c16;
  rand bit [1:0] x;
  int seen_m;
  int seen_q;
  int seen_k;
  function void post_randomize();
    store #(4)::put("a");
    store7::put("b");
    store #(4)::m["z"] = 40;
    store7::q[0] = 70;
    store7::q[1] = 71;
    store7::d[0] = 77;
    store #(4)::q.push_front(3);
    store7::k.delete(7);
    seen_m = store #(4)::m["a"] + store #(4)::m.num();
    seen_q = store7::q[1] + store7::q.size();
    seen_k = store #(4)::k[4] + store7::k.exists(7);
  endfunction
endclass

module top_c17;
  R_c16 r;
  int failures;
  initial begin
    r = new;
    store #(4)::d = new[2];
    store7::d = new[2];
    if (!r.randomize()) begin
      $display("FAIL randomize");
      failures++;
    end
    if (store #(4)::m.num() != 2 || store #(4)::m["a"] != 4
        || store #(4)::m["z"] != 40) begin
      $display("FAIL m4 %0d", store #(4)::m.num());
      failures++;
    end
    if (store7::m.num() != 1 || store7::m["b"] != 7) begin
      $display("FAIL m7 %0d", store7::m.num());
      failures++;
    end
    if (store #(4)::q.size() != 2 || store #(4)::q[0] != 3
        || store #(4)::q[1] != 4) begin
      $display("FAIL q4 %0d", store #(4)::q.size());
      failures++;
    end
    if (store7::q.size() != 2 || store7::q[0] != 70 || store7::q[1] != 71) begin
      $display("FAIL q7 %0d", store7::q.size());
      failures++;
    end
    if (store #(4)::d[1] != 4 || store #(4)::d[0] != 0 || store7::d[1] != 7
        || store7::d[0] != 77) begin
      $display("FAIL d %0d %0d %0d", store #(4)::d[1], store7::d[1],
               store7::d[0]);
      failures++;
    end
    if (store #(4)::k.num() != 1 || store #(4)::k[4] != 40
        || store7::k.num() != 0) begin
      $display("FAIL k %0d %0d", store #(4)::k.num(), store7::k.num());
      failures++;
    end
    if (r.seen_m != 6 || r.seen_q != 73 || r.seen_k != 40) begin
      $display("FAIL seen %0d %0d %0d", r.seen_m, r.seen_q, r.seen_k);
      failures++;
    end
    if (store #(1)::m.num() != 0 || store #(1)::q.size() != 0
        || store #(1)::d.size() != 0 || store #(1)::k.num() != 0) begin
      $display("FAIL default");
      failures++;
    end
    // A method statement through the parameter value assignment itself
    // calls the specialization's container method (8.23, 8.25.1).
    store #(4)::q.push_back(5);
    store #(4)::k.delete(4);
    if (store #(4)::q.size() != 3 || store #(4)::q[2] != 5
        || store #(4)::k.num() != 0 || store7::q.size() != 2) begin
      $display("FAIL statement %0d %0d", store #(4)::q.size(),
               store #(4)::k.num());
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_static_initializers ====
// IEEE 1800-2017 8.9 and 8.25: a static property's initializer runs once,
// in the class specialization it belongs to, so it reads that
// specialization's parameters, constants and earlier static properties.
package static_pkg;
  int base = 40;
  class counter #(int P = 1);
    static int start = base + P;
  endclass
endpackage

class sized #(int P = 4);
  localparam int Q = P + 1;
  static int from_parameter = P;
  static int doubled = P * 2;
  static int from_constant = Q;
  static int from_static = doubled + 1;
  static logic [7:0] pattern = 8'hA5;
  static string name = {"w", "x"};
endclass

class plain;
  localparam int L = 11;
  static int from_local = L;
  static int chained = from_local * 2;
endclass

module top_c18;
  initial begin
    if (sized#(4)::from_parameter == 4 && sized#(7)::from_parameter == 7
        && sized#(4)::doubled == 8 && sized#(7)::doubled == 14
        && sized#(4)::from_constant == 5 && sized#(7)::from_constant == 8
        && sized#(4)::from_static == 9 && sized#(7)::from_static == 15
        && sized#(4)::pattern === 8'hA5 && sized#(4)::name == "wx"
        && plain::from_local == 11 && plain::chained == 22
        && static_pkg::counter#(2)::start == 42)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d %0d %0d %0d %h %s %0d %0d %0d",
        sized#(4)::from_parameter, sized#(7)::from_parameter,
        sized#(4)::doubled, sized#(7)::doubled,
        sized#(4)::from_constant, sized#(7)::from_constant,
        sized#(4)::from_static, sized#(7)::from_static,
        sized#(4)::pattern, sized#(4)::name,
        plain::from_local, plain::chained,
        static_pkg::counter#(2)::start);
  end
endmodule


// ==== sv_class_static_method_specialization ====
// IEEE 1800-2023 8.25.1: each specialization of a parameterized class has
// static properties and static methods of its own. A static method called
// through a specialization (`counter#(4)::bump()`, a typedef of one, or
// `counter#(P)::bump()` whose actual is the calling class's parameter) runs
// in that specialization: its static properties, its parameter values and
// its unqualified static calls are that specialization's, so two
// specializations keep separate statics. post_randomize runs the calls in
// the class method executor; the module makes the same calls through the
// compiled lowering, and both see one set of statics per specialization.
class counter_c20 #(int P = 1);
  static int n;
  static int total;
  static string tag;
  static function int step();
    n = n + P;
    return n;
  endfunction
  static function int bump();
    total = total + step();
    return total;
  endfunction
  static function int mark();
    if (P == 4)
      tag = "four";
    else
      tag = "seven";
    return P;
  endfunction
endclass

typedef counter_c20 #(7) counter7_c21;

class registry #(int P = 1);
  static function int add();
    return counter_c20 #(P)::bump();
  endfunction
endclass

class R_c19;
  rand bit [3:0] x;
  int seen4, seen7, seenr, n7, marked;
  string tag7;
  function void post_randomize();
    seen4 = counter_c20 #(4)::bump();
    seen7 = counter7_c21::bump();
    seenr = registry #(7)::add();
    marked = counter7_c21::mark() + counter_c20 #(4)::mark();
    n7 = counter7_c21::n;
    tag7 = counter7_c21::tag;
    counter_c20 #(4)::total = counter_c20 #(4)::total + 1;
  endfunction
endclass

module top_c22;
  R_c19 r;
  int ok1, ok2, v, failures;
  initial begin
    r = new;
    ok1 = r.randomize();
    ok2 = r.randomize();
    v = counter_c20 #(4)::bump();
    if (ok1 != 1 || ok2 != 1) begin
      $display("FAIL randomize %0d %0d", ok1, ok2);
      failures++;
    end
    // counter#(4): n 4, 8, 12; total 4+1, 5+8+1, 14+12.
    if (r.seen4 != 13 || counter_c20 #(4)::n != 12 || counter_c20 #(4)::total != 26
        || v != 26) begin
      $display("FAIL counter4 %0d %0d %0d %0d", r.seen4, counter_c20 #(4)::n,
        counter_c20 #(4)::total, v);
      failures++;
    end
    // counter#(7) through the typedef and through registry#(7):
    // n 7, 14, 21, 28; total 7, 21, 42, 70.
    if (r.seen7 != 42 || r.seenr != 70 || r.n7 != 28
        || counter7_c21::n != 28 || counter_c20 #(7)::total != 70) begin
      $display("FAIL counter7 %0d %0d %0d %0d %0d", r.seen7, r.seenr, r.n7,
        counter7_c21::n, counter_c20 #(7)::total);
      failures++;
    end
    if (r.marked != 11 || r.tag7 != "seven" || counter_c20 #(4)::tag != "four"
        || counter7_c21::tag != "seven") begin
      $display("FAIL tag %0d %s %s %s", r.marked, r.tag7, counter_c20 #(4)::tag,
        counter7_c21::tag);
      failures++;
    end
    // The default specialization (P = 1) was never called.
    if (counter_c20 #(1)::n != 0 || counter_c20 #(1)::total != 0
        || counter_c20 #(1)::tag != "") begin
      $display("FAIL default %0d %0d", counter_c20 #(1)::n, counter_c20 #(1)::total);
      failures++;
    end
    if (failures == 0)
      $display("PASS");
  end
endmodule


// ==== sv_class_static_task_specialization ====
// IEEE 1800-2023 8.25.1, 8.10: a static task called as a statement through
// a specialization (`counter#(4)::tick(2);`, a typedef of one, or
// `counter#(P)::tick(1);` whose actual is the calling class's parameter)
// runs in that specialization, on its static properties and parameter
// values; a static void function called as a statement in a class method
// does too. R::run makes the calls in a class method; the module makes the
// same calls in its own process. counter#(1), the default specialization,
// is never called and keeps its statics at zero.
class counter_c24 #(int P = 1);
  static int n;
  static int t;
  static function void add();
    n = n + P;
  endfunction
  static task tick(int times);
    repeat (times) t = t + P;
  endtask
endclass

typedef counter_c24 #(7) counter7_c25;

class relay #(int P = 1);
  static task forward();
    counter_c24 #(P)::tick(1);
  endtask
endclass

class R_c23;
  task run();
    counter_c24 #(4)::tick(1);
    counter7_c25::tick(1);
    counter_c24 #(4)::add();
    counter7_c25::add();
    relay #(7)::forward();
  endtask
endclass

module top_c26;
  R_c23 r;
  int failures;
  initial begin
    r = new;
    r.run();
    counter_c24 #(4)::tick(2);
    counter7_c25::tick(1);
    relay #(4)::forward();
    counter_c24 #(4)::add();
    // tick: counter#(4) 1 + 2 + 1 = 4 calls of +4; counter7 1 + 1 + 1
    // = 3 calls of +7. add: one call each from R::run, one more on
    // counter#(4) from the module.
    if (counter_c24 #(4)::t != 16 || counter7_c25::t != 21 || counter_c24 #(1)::t != 0) begin
      $display("FAIL tick %0d %0d %0d", counter_c24 #(4)::t, counter7_c25::t,
               counter_c24 #(1)::t);
      failures++;
    end
    if (counter_c24 #(4)::n != 8 || counter7_c25::n != 7 || counter_c24 #(1)::n != 0) begin
      $display("FAIL add %0d %0d %0d", counter_c24 #(4)::n, counter7_c25::n,
               counter_c24 #(1)::n);
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_static_unreferenced ====
// IEEE 1800-2023 3.12.1, 6.21, 8.9: the classes of a compilation unit's
// $unit scope belong to the design with the unit; their static properties
// are initialized before any initial procedure starts whether or not the
// design names the class, so the initializers of reg_a and reg_b, which
// nothing refers to, each register once with K.
class K_c27;
  static int hits;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

class reg_a;
  static int registered = K_c27::hit();
endclass

class reg_b;
  static int registered = K_c27::hit();
endclass

module top_c28;
  initial begin
    if (K_c27::hits == 2)
      $display("PASS");
    else
      $display("FAIL hits=%0d", K_c27::hits);
  end
endmodule


// ==== sv_class_static_vif_member_specialization ====
// IEEE 1800-2023 8.25.1, 8.9, 25.9: `C#(actuals)::p.m` selects member m of
// the interface instance that static property p of the specialization
// C#(actuals) designates. A static property inherited from a base
// specialization is read through the derived one (8.13), and each
// specialization of Tagged has its own handle (8.25):
//   DerivedStore#(virtual counter_if)::handle designates first (count 3),
//   Tagged#(1)::handle second (count 7), Tagged#(2)::handle first (3).
interface counter_if ();
  int count = 0;
endinterface

class Store #(type T = int);
  static T handle;
  static function void set(input T value);
    handle = value;
  endfunction
endclass

class DerivedStore #(type T = int) extends Store #(T);
endclass

class Tagged #(int N = 0);
  static virtual counter_if handle;
endclass

module sv_class_static_vif_member_specialization;
  counter_if first ();
  counter_if second ();
  int derived, one, two;
  initial begin
    first.count = 3;
    second.count = 7;
    DerivedStore#(virtual counter_if)::set(first);
    Tagged#(1)::handle = second;
    Tagged#(2)::handle = first;
    derived = DerivedStore#(virtual counter_if)::handle.count;
    one = Tagged#(1)::handle.count;
    two = Tagged#(2)::handle.count;
    if (derived == 3 && one == 7 && two == 3)
      $display("PASS");
    else
      $display("FAIL derived=%0d one=%0d two=%0d", derived, one, two);
  end
endmodule


// ==== sv_class_two_state_property_write ====
// IEEE 1800-2023 6.3.2.1, 6.11.2, 10.7: assigning a value with X or Z bits
// to a 2-state class property stores 0 for each of them; a 4-state property
// keeps them. Checked for int, bit vector, byte, a typedef of bit and a
// static property, written in post_randomize (the class method executor),
// in a method the module calls, and from the module.
typedef bit [3:0] bnib;
typedef logic [3:0] nib;

class P_c29;
  rand bit [1:0] x;
  int i;
  int k;
  bit [3:0] b;
  byte y;
  bnib bn;
  nib l;
  static int s;

  function void write();
    i = 'x;
    b = 4'bz1x0;
    y = 8'bxxzz1100;
    bn = 'z;
    l = 4'bx1z0;
    k = l;
    s = 'x;
  endfunction

  function void post_randomize();
    write();
  endfunction
endclass

module top_c30;
  P_c29 p;
  int failures;

  task automatic expect_written(string where);
    if (p.i !== 0 || p.b !== 4'b0100 || p.y !== 8'b00001100
        || p.bn !== 4'b0000 || p.l !== 4'bx1z0 || p.k !== 4
        || P_c29::s !== 0) begin
      $display("FAIL %s %b %b %b %b %b %0d %b", where, p.i, p.b, p.y, p.bn,
               p.l, p.k, P_c29::s);
      failures++;
    end
  endtask

  initial begin
    p = new;
    if (!p.randomize()) begin
      $display("FAIL randomize");
      failures++;
    end
    expect_written("post_randomize");
    p = new;
    P_c29::s = 7;
    p.write();
    expect_written("call");
    p = new;
    P_c29::s = 7;
    p.i = 'x;
    p.b = 4'bz1x0;
    p.y = 8'bxxzz1100;
    p.bn = 'z;
    p.l = 4'bx1z0;
    p.k = p.l;
    P_c29::s = 'x;
    expect_written("module");
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_type_parameter_struct_member_select ====
// IEEE 1800-2023 8.25, 7.2, 6.18: a property declared with a class type
// parameter has the type the specialization binds, here a structure type:
// its members are selected through the handle (`e.v.a`) whether the actual
// is written (`E#(u_t)`, unpacked) or taken from the parameter's default
// (`D` with V = s_t, packed), and `$bits` of the property is the
// structure's width. Expected values from the LRM and Vivado xsim 2025.2.1.
typedef struct { int a_c31; byte b_c32; } sv_ctps_u_t;
typedef struct packed { logic [3:0] a_c31; logic [7:0] b_c32; } sv_ctps_s_t;

class sv_ctps_e #(type V = int);
  V v;
endclass

class sv_ctps_d #(type V = sv_ctps_s_t);
  V v;
endclass

module sv_class_type_parameter_struct_member_select;
  sv_ctps_e #(sv_ctps_u_t) e;
  sv_ctps_d d;
  initial begin
    e = new;
    d = new;
    e.v.a_c31 = 7;
    e.v.b_c32 = 3;
    d.v.a_c31 = 4'h5;
    d.v.b_c32 = 8'h3c;
    if (e.v.a_c31 == 7 && e.v.b_c32 == 3 && d.v.a_c31 == 4'h5 && d.v.b_c32 == 8'h3c
        && d.v == 12'h53c && $bits(d.v) == 12)
      $display("PASS");
    else
      $display("FAIL e.v.a=%0d e.v.b=%0d d.v=%h bits=%0d", e.v.a_c31, e.v.b_c32,
        d.v, $bits(d.v));
  end
endmodule


// ==== sv_class_type_parameter_typedef_chain ====
// IEEE 1800-2023 6.18, 8.25.1: a typedef of a typedef selected through a
// class type parameter (`typedef V::tt u_t` with `typedef t tt;` and
// `typedef T t;` in V's class) is the type V's class binds T to: shortint
// for the default actual, byte for `#(sv_tptc_ws#(byte))`. Expected values
// from the LRM and Vivado xsim 2025.2.1.
class sv_tptc_ws #(type T = int);
  typedef T t;
  typedef t tt;
endclass

class sv_tptc_e #(type V = sv_tptc_ws#(shortint));
  typedef V::tt u_t;
  u_t x;
  function new(); x = '1; endfunction
  function int width(); return $bits(x); endfunction
endclass

module sv_class_type_parameter_typedef_chain;
  initial begin
    static int failures = 0;
    static sv_tptc_e e = new;
    static sv_tptc_e #(sv_tptc_ws#(byte)) eb = new;
    if (e.width() != 16 || e.x != -1) begin
      failures++; $display("FAIL e w=%0d x=%0d", e.width(), e.x);
    end
    if (eb.width() != 8 || eb.x != -1) begin
      failures++; $display("FAIL eb w=%0d x=%0d", eb.width(), eb.x);
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_typedef_packed_over_named_actual ====
// IEEE 1800-2023 7.4.1, 8.25, 8.25.1: packed arrays are made of the single
// bit types, enumerated types and other packed arrays and structures, so a
// class typedef `T [d]` over a class type parameter T is a packed array of
// T's actual, whatever names the actual: an enumeration type (2 bits per
// element), a typedef of a vector, or a vector written in place. The same
// holds for a class property `U [1:0]`, and for a typedef selected through
// a module type parameter bound to the class (`V::arr_t`), the class actual
// written as a type name. Expected values are from the LRM; not verified on
// a commercial simulator.
typedef enum logic [1:0] { E0, E1, E2 } pair_t;
typedef logic [2:0] tri_t;

class owner #(int W = 4, type T = logic);
  typedef T [1:0] two_t;
  typedef T [W-1:0] many_t;
endclass

class holder #(type U = bit);
  U [1:0] p;
endclass

class elements #(type U = bit);
  typedef U [2:0] arr_t;
endclass

module selector #(type V = elements#(bit));
  V::arr_t a;
endmodule

module sv_class_typedef_packed_over_named_actual;
  owner#(4, pair_t)::two_t pairs;
  owner#(3, pair_t)::many_t many_pairs;
  owner#(4, tri_t)::two_t tris;
  owner#(4, tri_t)::many_t many_tris;
  owner#(4, logic [2:0])::two_t vectors;
  selector #(elements#(pair_t)) by_name();
  selector #(elements#(tri_t)) by_typedef();
  selector defaulted();

  initial begin
    holder#(logic) single;
    holder#(tri_t) triple;
    single = new;
    triple = new;
    if ($bits(pairs) != 4) $fatal(1, "owner#(4, pair_t)::two_t: %0d", $bits(pairs));
    if ($bits(many_pairs) != 6)
      $fatal(1, "owner#(3, pair_t)::many_t: %0d", $bits(many_pairs));
    if ($bits(tris) != 6) $fatal(1, "owner#(4, tri_t)::two_t: %0d", $bits(tris));
    if ($bits(many_tris) != 12)
      $fatal(1, "owner#(4, tri_t)::many_t: %0d", $bits(many_tris));
    if ($bits(vectors) != 6)
      $fatal(1, "owner#(4, logic [2:0])::two_t: %0d", $bits(vectors));
    if ($bits(by_name.a) != 6)
      $fatal(1, "elements#(pair_t)::arr_t: %0d", $bits(by_name.a));
    if ($bits(by_typedef.a) != 9)
      $fatal(1, "elements#(tri_t)::arr_t: %0d", $bits(by_typedef.a));
    if ($bits(defaulted.a) != 3)
      $fatal(1, "elements#(bit)::arr_t: %0d", $bits(defaulted.a));
    if ($bits(single.p) != 2) $fatal(1, "holder#(logic).p: %0d", $bits(single.p));
    if ($bits(triple.p) != 6) $fatal(1, "holder#(tri_t).p: %0d", $bits(triple.p));
    // The elements are the actual's: indexing selects one of them.
    tris = 6'b101_011;
    if (tris[1] !== 3'b101 || tris[0] !== 3'b011)
      $fatal(1, "owner#(4, tri_t)::two_t elements: %b", tris);
    triple.p = 6'b110_001;
    if (triple.p[1] !== 3'b110) $fatal(1, "holder#(tri_t).p[1]: %b", triple.p[1]);
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_class_typedef_through_specialization ====
// IEEE 1800-2023 6.18, 8.25 and 8.25.1: a typedef declared in a
// parameterized class whose type depends on the class's type parameter
// (`typedef R #(this_type) type_id`), selected through a written
// specialization (`D #(bit)::type_id`), names the type that specialization
// declares: `D #(bit)::type_id::create()` calls the static method of
// R #(D #(bit)) and returns an object of D #(bit), and `D #(byte)` selects
// R #(D #(byte)).
// Expected values from the LRM and Vivado xsim 2025.2.1.
class sv_ctts_registry #(type T = int);
  static int made;
  static function T create();
    T t = new;
    made++;
    return t;
  endfunction
endclass

class sv_ctts_item #(type P = int);
  typedef sv_ctts_item #(P) this_type;
  typedef sv_ctts_registry #(this_type) type_id;
  int w = $bits(P);
endclass

module sv_class_typedef_through_specialization;
  initial begin
    static sv_ctts_item #(bit) d = sv_ctts_item#(bit)::type_id::create();
    static sv_ctts_item #(byte) e = sv_ctts_item#(byte)::type_id::create();
    static sv_ctts_item #(byte) f = sv_ctts_item#(byte)::type_id::create();
    int made_bit, made_byte;
    made_bit = sv_ctts_registry#(sv_ctts_item#(bit))::made;
    made_byte = sv_ctts_registry#(sv_ctts_item#(byte))::made;
    if (d.w == 1 && e.w == 8 && f.w == 8 && made_bit == 1 && made_byte == 2)
      $display("PASS");
    else
      $display("FAIL w=%0d/%0d/%0d made=%0d/%0d",
               d.w, e.w, f.w, made_bit, made_byte);
  end
endmodule


// ==== sv_class_typedef_through_type_parameter_20261125 ====
// IEEE 1800-2023 8.25.1, 6.18: in class Q #(type X), `typedef X::word_t
// xw_t` names the typedef word_t of the class specialization X is bound to;
// Q#(P#(10))::xw_t is P#(10)::word_t (10 bits) and Q#()::xw_t is
// P#(8)::word_t (8 bits, X's default). A typedef of that typedef
// (`typedef X::dword_t xdw_t`, dword_t = word_t [1:0]) follows it: 6 bits
// for Q#(P#(3)), 16 for Q#().
// Values checked on Vivado xsim 2025.2.1.
class P_c33 #(int W = 4);
  typedef logic [W-1:0] word_t;
  typedef word_t [1:0] dword_t;
endclass

class Q_c34 #(type X = P_c33#(8));
  typedef X::word_t xw_t;
  typedef X::dword_t xdw_t;
endclass

module sv_class_typedef_through_type_parameter_20261125;
  Q_c34#(P_c33#(10))::xw_t v;
  Q_c34#(P_c33#(3))::xdw_t w;
  Q_c34#()::xw_t d;
  Q_c34#()::xdw_t dd;
  initial begin
    if ($bits(v) == 10 && $bits(w) == 6 && $bits(d) == 8 && $bits(dd) == 16)
      $display("PASS");
    else
      $display("FAIL v=%0d w=%0d d=%0d dd=%0d", $bits(v), $bits(w), $bits(d),
        $bits(dd));
  end
endmodule


// ==== sv_constraint_handle_array_member_select ====
// IEEE 1800-2023 18.5.9, 18.5.12 and 8.18: a constraint selects a member of
// each object of an array of rand class handles (`o[i].m`); the member is the
// property of the handles' declared class (of two rand properties), and the
// solver variable is the one each object holds (gate BE R5: found by the
// selected property's identity, never by matching variable names).
class inner;
  rand bit [3:0] m;
  rand bit [3:0] b;
endclass
class outer;
  rand inner o[2];
  function new;
    foreach (o[i]) o[i] = new;
  endfunction
  constraint c {
    foreach (o[i]) {
      o[i].m == i + 3;
    }
  }
endclass
module top_c35;
  initial begin
    static outer x = new;
    if (!x.randomize())
      $display("FAIL randomize");
    else if (x.o[0].m == 3 && x.o[1].m == 4)
      $display("PASS");
    else
      $display("FAIL m=%0d,%0d", x.o[0].m, x.o[1].m);
  end
endmodule


// ==== sv_dependent_type_actual_20261125 ====
// IEEE 1800-2023 8.25.1, 6.20.3, 23.10: in a module with a type parameter
// V bound to a class, `V::t` is a dependent name: it names the typedef t of
// the class specialization V is bound to in each instance of the module.
// As the actual of a module type parameter (holder #(V::t)) and of a class
// type parameter (E #(V::t)::x_t) it is that type: logic [3:0] [1:0] (8 bits)
// for the default W#(logic [3:0]), 16 bits for W#(logic [7:0]) and 6 bits
// for W#(logic [2:0]).
// The local declaration (`direct`) and the class actual (`through_class`)
// were checked on Vivado xsim 2025.2.1; xsim 2025.2.1 sizes
// holder #(V::t) by V's default (8 bits) in every instance, which 6.20.3
// does not allow, so the module-actual values are from the LRM.
class W_c36 #(type U = int);
  typedef U [1:0] t;
endclass

class E #(type T = bit);
  typedef T x_t;
endclass

module sv_dependent_type_actual_holder #(type T = bit) (output int bits);
  T h;
  assign bits = $bits(h);
endmodule

module sv_dependent_type_actual_m #(type V = W_c36#(logic [3:0])) (
    output int direct_bits, output int holder_bits, output int class_bits);
  V::t direct;
  E #(V::t)::x_t through_class;
  sv_dependent_type_actual_holder #(V::t) hv (holder_bits);
  assign direct_bits = $bits(direct);
  assign class_bits = $bits(through_class);
endmodule

module sv_dependent_type_actual_20261125;
  int dd, dh, dc, bd, bh, bc, ld, lh, lc;
  sv_dependent_type_actual_m d (dd, dh, dc);
  sv_dependent_type_actual_m #(W_c36#(logic [7:0])) b (bd, bh, bc);
  sv_dependent_type_actual_m #(.V(W_c36#(logic [2:0]))) l (ld, lh, lc);
  initial begin
    #1;
    if (dd == 8 && dh == 8 && dc == 8 && bd == 16 && bh == 16 && bc == 16
        && ld == 6 && lh == 6 && lc == 6)
      $display("PASS");
    else
      $display("FAIL d=%0d/%0d/%0d b=%0d/%0d/%0d l=%0d/%0d/%0d", dd, dh,
        dc, bd, bh, bc, ld, lh, lc);
  end
endmodule
