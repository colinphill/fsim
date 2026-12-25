// fsim: top=top top=top_c1 top=top_c2 top=top_c3 top=top_c4 top=top_c5 top=top_c6 top=sv_class_typed_constructor_specialization top=top_c7 top=top_c8 top=top_c9 top=top_c10 top=top_c11 top=sv_class_virtual_parameterized top=sv_covergroup_automatic_bins top=sv_covergroup_automatic_bins_edges top=sv_covergroup_class_objects top=sv_covergroup_construction_options top=sv_covergroup_expressions top=sv_covergroup_instance_per_occurrence top=sv_covergroup_instance_weight top=sv_covergroup_item_coverage top=sv_covergroup_option_function_value top=sv_covergroup_option_nonblocking top=sv_covergroup_sample_times
// SPDX-License-Identifier: Apache-2.0
// Topic file: 22 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_class_instance_statics ====
// IEEE 1800-2023 6.22, 8.9, 8.25 and 27.4: a class declared in a module,
// interface or program is a distinct type in each instance, and one declared
// in a loop generate in each generated scope. Each has static properties of
// its own, initialized with that instance's parameters or that scope's
// genvars; its methods read them; and a virtual call through a package base
// class runs the override of the object's own instance.
package results_pkg;
  virtual class base;
    pure virtual function int get();
  endclass
  base all[$];
  int passed = 0;
  function automatic int sum();
    int s = 0;
    foreach (all[i]) s += all[i].get();
    return s;
  endfunction
endpackage

module unit_m #(parameter int W = 8) ();
  class counter extends results_pkg::base;
    static int scaled = W * 2;
    static int made = 0;
    int k;
    function new(); k = W; made++; endfunction
    virtual function int get(); return W * 1000 + made; endfunction
    static function int peek(); return scaled + made; endfunction
  endclass
  class sized #(int K = 1);
    static int start = W * 100 + K;
    function int get(); return W * 10 + K; endfunction
  endclass
  initial begin
    counter c;
    sized #(3) s;
    c = new;
    s = new;
    results_pkg::all.push_back(c);
    #1;
    if (counter::scaled == W * 2 && counter::made == 1
        && counter::peek() == W * 2 + 1 && c.k == W
        && sized#(3)::start == W * 100 + 3 && s.get() == W * 10 + 3)
      results_pkg::passed++;
    else
      $display("FAIL %m %0d %0d %0d %0d %0d", counter::scaled, counter::made,
        counter::peek(), sized#(3)::start, s.get());
  end
endmodule

module gen_m;
  bit ok[1:3];
  results_pkg::base items[1:3];
  for (genvar i = 1; i <= 3; i++) begin : g
    class item extends results_pkg::base;
      static int step = i * 2;
      static int made = 0;
      int k;
      function new(); k = i * 10; made++; endfunction
      virtual function int get(); return step + k; endfunction
    endclass
    initial begin
      item h;
      h = new;
      items[i] = h;
      #1;
      ok[i] = item::step == i * 2 && item::made == 1 && h.get() == i * 12;
      if (!ok[i])
        $display("FAIL %m %0d %0d %0d", item::step, item::made, h.get());
    end
  end
  initial begin
    #2;
    foreach (ok[i])
      if (ok[i]) begin
        results_pkg::passed++;
        results_pkg::all.push_back(items[i]);
      end
  end
endmodule

interface bus_if #(parameter int D = 2) ();
  class tag;
    static int depth = D * 3;
  endclass
  initial begin
    #1;
    if (tag::depth == D * 3)
      results_pkg::passed++;
    else
      $display("FAIL %m %0d", tag::depth);
  end
endinterface

module top;
  unit_m #(.W(8)) a ();
  unit_m #(.W(16)) b ();
  unit_m #(.W(16)) c ();
  gen_m g ();
  bus_if #(.D(2)) i2 ();
  bus_if #(.D(5)) i5 ();
  initial begin
    #5;
    if (results_pkg::passed == 8 && results_pkg::sum() == 40075)
      $display("PASS");
    else
      $display("FAIL passed=%0d sum=%0d", results_pkg::passed,
        results_pkg::sum());
  end
endmodule


// ==== sv_class_localparam_replication_compare ====
// IEEE 1800-2023 8.25, 11.4.12.1, 11.6.1: inside a method of a
// specialization, a replication counted by a class local parameter has the
// specialization's width: in C #(3), W = 6 and {W{1'b1}} is 6'h3f, equal to
// a 6-bit vector of ones; in the default C, W = 8. Expected values from the
// LRM (not verified on a commercial simulator).
module top_c1;
  class C #(int N = 4);
    localparam int W = N * 2;
    function bit all_ones();
      logic [W-1:0] v;
      v = '1;
      return v == {W{1'b1}};
    endfunction
    function int replication_width();
      return $bits({W{1'b1}});
    endfunction
  endclass

  C #(3) a;
  C c;
  int failures;

  initial begin
    a = new;
    c = new;
    if (!a.all_ones() || !c.all_ones()) failures++;
    if (a.replication_width() != 6 || c.replication_width() != 8) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_method_default_this ====
// IEEE 1800-2023 13.5.3: a default argument is evaluated in the scope that
// declares the subroutine each time a call uses it. For a class method that
// scope is the class, so a default that calls a method or reads a property
// of the class (`T data = get_default_data()`, as uvm_event#(T)::trigger
// declares it) uses the object the method is called on: each call through
// a handle, a function call in an expression, a task call and a call of
// the overriding class all see their own object's value.
module top_c2;
  class C;
    int dflt;
    int last;
    function new(int d); dflt = d; endfunction
    virtual function int get_default(); return dflt; endfunction
    virtual function void trigger(int data = get_default());
      last = data;
    endfunction
    function int twice(int data = dflt + get_default());
      return data;
    endfunction
    task wait_and_set(int delay = dflt);
      #delay last = delay;
    endtask
  endclass

  class D extends C;
    function new(int d); super.new(d); endfunction
    virtual function int get_default(); return dflt * 10; endfunction
  endclass

  int failures;

  initial begin
    static C a = new(7);
    static C b = new(9);
    static D d = new(4);
    static C as_c = d;
    a.trigger();
    b.trigger();
    if (a.last != 7 || b.last != 9) failures++;
    a.trigger(3);
    if (a.last != 3) failures++;
    as_c.trigger();
    if (d.last != 40) failures++;
    if (a.twice() != 14 || b.twice(1) != 1 || d.twice() != 44) failures++;
    b.wait_and_set();
    if (b.last != 9 || $time != 9) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_scope_type_parameter_property ====
// IEEE 1800-2023 8.25, 8.25.1, 6.18: a local type parameter of a class
// selects a typedef through its type parameter X bound to a specialization
// of a type-parameterized class (`localparam type T1 = X::T`), and types a
// property with it: the typedef is the bound specialization's, byte for
// C #(byte), shortint for C #(shortint) and the default bit for C.
module top_c3;
  class C #(type U = bit);
    typedef U T;
  endclass

  class P #(type X = C);
    localparam type T1 = X::T;
    T1 x;
    function int bits();
      return $bits(x);
    endfunction
  endclass

  int failures;

  initial begin
    static P #(C #(byte)) pb = new;
    static P #(C #(shortint)) ps = new;
    static P pd = new;
    if ($bits(pb.x) != 8 || $bits(ps.x) != 16 || $bits(pd.x) != 1)
      failures++;
    if (pb.bits() != 8 || ps.bits() != 16 || pd.bits() != 1) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_string_parameter_concatenation ====
// IEEE 1800-2023 8.25, 8.25.1, 11.4.12.2: a string class parameter in a
// string concatenation inside a static method called through a class scope
// (`S #("z")::tag()`) and inside an instance method is the
// specialization's value, not the default. Expected values from the LRM
// (not verified on a commercial simulator).
module top_c4;
  class S #(string NAME = "dflt");
    static function string tag();
      return {NAME, "!"};
    endfunction
    function string twice();
      return {NAME, NAME};
    endfunction
  endclass

  S #("abc") s;
  int failures;

  initial begin
    s = new;
    if (S #("z")::tag() != "z!" || S #()::tag() != "dflt!") failures++;
    if (s.twice() != "abcabc") failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_super_method_statement_20261126 ====
// IEEE 1800-2023 8.15, 8.20, 13.4.1: `super.f(x);` called as a statement in
// an override runs the base class's method itself, never the override of
// the object's class (no recursion), whether the base method is virtual and
// the override is declared virtual or not; a void function and a task both.
// The value form `return super.g(x) * 2;` is the guard. Expected values
// from the LRM and Vivado xsim 2025.2.1.
module top_c5;
  class P;
    int k;
    int trail;
    virtual function void f(int x);
      k = x;
      trail = trail * 10 + 1;
    endfunction
    virtual function void h(int x);
      k = k + x;
    endfunction
    virtual task t(int x);
      k = k * x;
    endtask
    virtual function int g(int x);
      return x + 1;
    endfunction
  endclass
  class E extends P;
    virtual function void f(int x);
      super.f(x + 1);
      trail = trail * 10 + 2;
    endfunction
    // Not declared virtual: still an override of the virtual P::h (8.20).
    function void h(int x);
      super.h(x * 3);
    endfunction
    virtual task t(int x);
      super.t(x + 1);
    endtask
    virtual function int g(int x);
      return super.g(x) * 2;
    endfunction
  endclass
  class F extends E;
    virtual function void f(int x);
      super.f(x * 2);
      trail = trail * 10 + 3;
    endfunction
  endclass

  initial begin
    E e;
    P p;
    F q;
    static int failures = 0;
    e = new;
    p = e;
    p.f(9);
    if (e.k != 10 || e.trail != 12) begin
      $display("FAIL statement form k=%0d trail=%0d", e.k, e.trail);
      failures++;
    end
    p.h(2);
    if (e.k != 16) begin
      $display("FAIL non-virtual override k=%0d", e.k);
      failures++;
    end
    p.t(3);
    if (e.k != 64) begin
      $display("FAIL task form k=%0d", e.k);
      failures++;
    end
    if (p.g(4) != 10 || e.g(1) != 4) begin
      $display("FAIL value form %0d %0d", p.g(4), e.g(1));
      failures++;
    end
    q = new;
    p = q;
    p.f(5);
    if (q.k != 11 || q.trail != 123) begin
      $display("FAIL chain k=%0d trail=%0d", q.k, q.trail);
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_class_type_parameter_base_virtual ====
// IEEE 1800-2023 8.20, 8.25: a parameterized class may extend its type
// parameter (`class port #(type IF = root) extends IF`), so a specialization
// inherits the virtual methods of the class its actual names, and the
// methods the class declares itself are further virtual methods. A call
// through a handle runs the override the object's class selects: here a
// method of the parameterized class (connect), one of the actual's (put)
// and one both declare (name), through handles of each type.
module top_c6;
  class root;
    virtual function string name(); return "root"; endfunction
  endclass

  class put_if #(type T = int);
    virtual function void put(T t); endfunction
    virtual function void get(output T t); t = 0; endfunction
    virtual function string name(); return "put_if"; endfunction
  endclass

  class port #(type IF = root) extends IF;
    typedef port #(IF) this_type;
    this_type provider;
    int connected;
    virtual function void connect(this_type p);
      provider = p;
      connected++;
    endfunction
    virtual function string name(); return "port"; endfunction
  endclass

  class put_port #(type T = int) extends port #(put_if #(T));
    T last;
    virtual function void put(T t); last = t; endfunction
  endclass

  int failures;

  initial begin
    static put_port #(int) a = new;
    static put_port #(int) b = new;
    static port #(put_if #(int)) as_port = a;
    static put_if #(int) as_if = a;
    static port #(root) plain = new;
    static root as_root = plain;
    as_port.connect(b);
    a.connect(b);
    as_if.put(5);
    if (a.connected != 2 || a.provider != b || a.last != 5)
      failures++;
    if (as_if.name() != "port" || as_port.name() != "port"
        || as_root.name() != "port")
      failures++;
    plain.connect(plain);
    if (plain.connected != 1 || plain.provider != plain)
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_typed_constructor_specialization ====
// IEEE 1800-2023 8.8, 8.25, 6.22: classes declared inside a module. A typed
// constructor call `C#(.t(23))::new` constructs an object of the
// specialization it names, C#(23), whatever the handle it is assigned to;
// the class's default specialization (t = 12) is never named. The
// constructor sees t = 23 (a = 41 - 23 = 18) and the object casts to a
// C#(23) handle of the same instance. A plain `new` through a C#(23) handle
// builds the same specialization, so its object casts back from a base
// handle as well (a = 40 - 23 = 17), and not to a C#(24) handle. Expected
// values from the LRM and Vivado xsim 2025.2.1.
module sv_class_typed_constructor_specialization;
  class sv_ctcs_base;
    int s = 2;
    function new(int def = 3);
      s = def;
    endfunction
  endclass

  class sv_ctcs_param #(int t = 12) extends sv_ctcs_base;
    int a;
    function new(int def = 42);
      super.new(def + 3);
      a = def - t;
    endfunction
  endclass

  sv_ctcs_base base_obj, plain_base;
  sv_ctcs_param #(23) typed, plain, plain_cast;
  sv_ctcs_param #(24) other;
  initial begin
    base_obj = sv_ctcs_param#(.t(23))::new(.def(41));
    plain = new(40);
    plain_base = plain;
    if ($cast(typed, base_obj) && base_obj.s == 44 && typed.a == 18
        && $cast(plain_cast, plain_base) && plain_cast.a == 17
        && plain_base.s == 43 && !$cast(other, plain_base) && other == null)
      $display("PASS");
    else
      $display("FAIL s=%0d", base_obj.s);
  end
endmodule


// ==== sv_class_typedef_scope_import ====
// IEEE 1800-2023 6.18, 8.23, 8.25.1, 26.3: a typedef of a class
// specialization names that specialization, so `T::m()` through it calls the
// static method of the specialization, on its own static properties, as
// `C#(8)::m()` does. The typedef here is a package item made visible by a
// wildcard import and by an explicit import, and is also used by its
// qualified name: each acts on registry#(8) or registry#(2) and leaves the
// default specialization, registry#(4), untouched.
package tsi_p;
  class registry #(int W = 4);
    static int count;
    static logic [W-1:0] last;
    static function void add(int n, logic [W-1:0] tag);
      count += n;
      last = tag;
    endfunction
    static function int width();
      return W;
    endfunction
  endclass
  typedef registry #(8) wide_registry;
  typedef registry #(2) narrow_registry;
endpackage

module top_c7;
  import tsi_p::*;
  import tsi_p::narrow_registry;
  int failures;
  initial begin
    wide_registry::add(5, 8'hA5);
    tsi_p::wide_registry::add(7, 8'h3C);
    if (wide_registry::count != 12 || registry#(8)::count != 12
        || wide_registry::last !== 8'h3C || wide_registry::width() != 8)
      failures++;
    narrow_registry::add(3, 2'b10);
    if (narrow_registry::count != 3 || registry#(2)::last !== 2'b10
        || narrow_registry::width() != 2)
      failures++;
    if (registry#(4)::count != 0 || registry#()::width() != 4)
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_unfolded_parameters ====
// IEEE 1800-2023 8.25, 6.20.2: string and real value parameters of a class
// take their actuals in each specialization, in its methods and in a
// static method.
module top_c8;
  class S #(string NAME = "dflt", real SCALE = 1.5);
    function string name();
      return NAME;
    endfunction
    function real scaled(int x);
      return x * SCALE;
    endfunction
    static function string tag();
      return {NAME, "!"};
    endfunction
  endclass

  int failures;

  initial begin
    static S #("abc", 2.5) a = new;
    static S b = new;
    static S #(.NAME("q")) c = new;
    if (a.name() != "abc" || b.name() != "dflt" || c.name() != "q")
      failures++;
    if (a.scaled(4) != 10.0 || b.scaled(2) != 3.0 || c.scaled(2) != 3.0)
      failures++;
    if (S#()::tag() != "dflt!") failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_class_unit_localparam_width ====
// IEEE 1800-2023 8.25: a localparam of a parameterized class reads the
// specialization's parameters, so a width it gives inside a method, a
// method result and a static method is the specialization's: C#(3) sees
// W = 6, C#(5) sees W = 10, C#(7) sees 14 and the default C sees 8; the
// base C #(M + 1) of D #(4) sees 10.
module top_c9;
  class C #(int N = 4);
    localparam int W = N * 2;
    function int bits();
      logic [W-1:0] v;
      v = '1;
      return $bits(v);
    endfunction
    function logic [W-1:0] ones();
      return '1;
    endfunction
    static function int width();
      return W;
    endfunction
  endclass

  class D #(int M = 2) extends C #(M + 1);
  endclass

  int failures;

  initial begin
    static C #(3) a = new;
    static C #(5) b = new;
    static C c = new;
    static D #(4) d = new;
    if (a.bits() != 6 || b.bits() != 10 || c.bits() != 8) failures++;
    if ($bits(a.ones()) != 6 || a.ones() != 6'h3f) failures++;
    if ($bits(b.ones()) != 10 || b.ones() != 10'h3ff) failures++;
    if (C#(7)::width() != 14 || C#(3)::width() != 6) failures++;
    if (d.bits() != 10 || $bits(d.ones()) != 10) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule


// ==== sv_constant_unsigned_shift_count_batch57 ====
module top_c10;
  parameter inferred_logical = 8'shaa >> 3'sb110;
  parameter inferred_arithmetic = 8'shaa >>> 3'sb110;
  localparam logic [7:0] logical_right = 8'shaa >> 3'sb110;
  localparam logic signed [7:0] arithmetic_right = 8'shaa >>> 3'sb110;
  localparam logic [7:0] left_shift = 8'h03 << 3'sb110;
  localparam logic [7:0] large_logical = 8'shaa >> -1;
  localparam logic signed [7:0] large_arithmetic = 8'shaa >>> -1;
  localparam logic [7:0] unknown_count = 8'hff >> 3'bx01;
  localparam logic [7:0] wide_count = 8'hff << 80'h80000000000000000000;
  logic signed [7:0] value_in;
  logic signed [2:0] count;

  initial begin
    value_in = 8'shaa;
    count = 3'sb110;
    #1;
    if (inferred_logical !== 8'h02 || inferred_arithmetic !== 8'hfe)
      $fatal(1, "inferred parameter comparison lost width or signedness");
    if (logical_right !== 8'h02 || arithmetic_right !== 8'hfe
        || left_shift !== 8'hc0 || large_logical !== 8'h00
        || large_arithmetic !== 8'hff || unknown_count !== 8'hxx
        || wide_count !== 8'h00
        || (value_in >> count) !== logical_right
        || (value_in >>> count) !== arithmetic_right)
      $fatal(1, "shift count unsigned interpretation failed");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_container_declaration_initializers ====
// IEEE 1800-2023 7.9.11, 10.9.1, 10.9.2, 10.10, 6.8: a container
// declaration takes an assignment pattern or an unpacked array
// concatenation as its initializer, at every scope. An associative array
// takes `'{key: value}` entries, a `default:` value (what a read of a key
// with no entry returns, 7.8.6, 7.9.11) or both; a dynamic array or a
// queue takes elements, `{}` or a replication. String and packed elements
// alike, in a module, a package, an interface, a class (static and
// non-static properties), and a task (automatic and static variables).
package p;
  int pa[int] = '{2: 20, default: -1};
  string ps[$] = '{"m", "n"};
endpackage

interface ifc;
  int ia[int] = '{default: 9};
  byte iq[$] = '{2{8'h7f}};
endinterface

module top_c11;
  import p::*;

  int a1[int] = '{default: 7};
  int a2[int] = '{1: 10, 5: 50};
  int a3[int] = '{1: 10, default: 7};
  string a4[string] = '{"x": "y", default: "d"};
  logic [7:0] a5[int] = '{3: 8'hab, default: 8'h5a};
  int d1[] = '{1, 2, 3};
  int d2[] = {};
  int d3[] = '{3{4}};
  string d4[] = '{2{"z"}};
  int q1[$] = '{1, 2, 3};
  int q2[$] = {};
  int q3[$] = {1, 2};
  string q4[$] = '{"p", "q"};
  logic [7:0] q5[$] = '{8'h12, 8'h34};

  ifc i();
  int failures;

  class C;
    int ca[int] = '{4: 40, default: 3};
    string cq[$] = '{"c", "d"};
    static int sa[int] = '{default: 11};
    static string sq[$] = '{2{"s"}};
    function string summary();
      return $sformatf("%0d,%0d,%0d %0d:%s %0d,%0d %0d:%s", ca.num(), ca[4],
        ca[0], cq.size(), cq[1], sa.num(), sa[5], sq.size(), sq[1]);
    endfunction
  endclass

  task automatic check(string label, string got, string expected);
    if (got != expected) begin
      $display("FAIL %s: got '%s' expected '%s'", label, got, expected);
      failures++;
    end
  endtask

  task automatic local_containers(output string result);
    int la[int] = '{6: 60, default: 2};
    string lq[$] = '{"l", "m", "n"};
    int ld[] = '{2{5}};
    result = $sformatf("%0d,%0d,%0d %0d:%s %0d:%0d", la.num(), la[6], la[1],
      lq.size(), lq[2], ld.size(), ld[1]);
  endtask

  task static_containers(output string result);
    static int sa[int] = '{1: 1, default: 8};
    static int sq[$] = '{3, 4};
    result = $sformatf("%0d,%0d,%0d %0d:%0d", sa.num(), sa[1], sa[2],
      sq.size(), sq[1]);
  endtask

  initial begin
    static C c = new;
    string text;
    #1;
    check("default only", $sformatf("%0d,%0d", a1.num(), a1[9]), "0,7");
    check("keys", $sformatf("%0d,%0d,%0d,%0d", a2.num(), a2[1], a2[5], a2[2]),
      "2,10,50,0");
    check("keys and default",
      $sformatf("%0d,%0d,%0d", a3.num(), a3[1], a3[4]), "1,10,7");
    check("string keys and default",
      $sformatf("%0d,%s,%s", a4.num(), a4["x"], a4["q"]), "1,y,d");
    check("packed keys and default",
      $sformatf("%0d,%h,%h", a5.num(), a5[3], a5[0]), "1,ab,5a");
    check("dynamic elements", $sformatf("%0d,%0d", d1.size(), d1[2]), "3,3");
    check("dynamic empty", $sformatf("%0d", d2.size()), "0");
    check("dynamic replication",
      $sformatf("%0d,%0d", d3.size(), d3[2]), "3,4");
    check("dynamic strings", $sformatf("%0d,%s", d4.size(), d4[1]), "2,z");
    check("queue elements", $sformatf("%0d,%0d", q1.size(), q1[2]), "3,3");
    check("queue empty", $sformatf("%0d", q2.size()), "0");
    check("queue concatenation", $sformatf("%0d,%0d", q3.size(), q3[1]), "2,2");
    check("queue strings", $sformatf("%0d,%s", q4.size(), q4[1]), "2,q");
    check("queue packed", $sformatf("%0d,%h", q5.size(), q5[1]), "2,34");
    check("package", $sformatf("%0d,%0d,%0d %0d:%s", pa.num(), pa[2], pa[3],
      ps.size(), ps[0]), "1,20,-1 2:m");
    check("interface", $sformatf("%0d,%0d %0d:%h", i.ia.num(), i.ia[1],
      i.iq.size(), i.iq[1]), "0,9 2:7f");
    check("class", c.summary(), "1,40,3 2:d 0,11 2:s");
    local_containers(text);
    check("automatic task variables", text, "1,60,2 3:n 2:5");
    static_containers(text);
    check("static task variables", text, "1,1,8 2:4");
    if (failures == 0) begin
      $display("PASS");
    end
  end
endmodule


// ==== sv_covergroup_automatic_bins ====
// IEEE 1800-2023 19.5.3: a coverpoint that declares no bins has automatic
// bins over its values, N = min(2^M, auto_bin_max), the first N-1 taking
// floor(2^M/N) consecutive values each and the last the rest; one per named
// value of an enumeration. Ignore and illegal bins only take their values
// out of the automatic bins (19.5.5, 19.5.6). A coverpoint its iff never
// admits still has its bins, uncovered. A cross of automatic coverpoints
// has the cross of their bins (19.6). Coverage is the share of bins covered
// (19.11). Every expected value was checked on Vivado xsim 2025.2.1.
//   g1 2-bit, 0 and 1 sampled: 2/4 = 50
//   g2 8-bit, 0..3 sampled: one of 64 bins of 4 values = 1.5625
//   g3 enumeration of 3, one sampled: 33.33
//   g4 signed 3-bit, -4 and 3 sampled: 2/8 = 25
//   g5 auto_bin_max 3 on 2-bit: {0} {1} {2,3}, 3 sampled: 33.33
//   g6 ignore_bins {0}: bins {1} {2} {3}, 1 sampled: 33.33
//   g10 illegal_bins {3}: bins {0} {1} {2}, 1 sampled: 33.33
//   g7 pa 2-bit, 2 sampled: 25; pf never admitted: 0 of 2; group 12.5
//   g8 pa 25, pf 50, cross 1 of 8 = 12.5; group 29.17
//   g9 never sampled: 0
module sv_covergroup_automatic_bins;
  typedef enum {RED, GREEN, BLUE} color_t;
  bit [1:0] a; bit [7:0] b; color_t c; bit signed [2:0] s; bit [1:0] d;
  bit [1:0] e; bit f; bit en;
  covergroup g1; coverpoint a; endgroup
  covergroup g2; coverpoint b; endgroup
  covergroup g3; coverpoint c; endgroup
  covergroup g4; coverpoint s; endgroup
  covergroup g5; option.auto_bin_max = 3; coverpoint d; endgroup
  covergroup g6; coverpoint e { ignore_bins i = {0}; } endgroup
  covergroup g7; pa: coverpoint a; pf: coverpoint f iff (en); endgroup
  covergroup g8; pa: coverpoint a; pf: coverpoint f; x: cross pa, pf; endgroup
  covergroup g9; coverpoint a; endgroup
  covergroup g10; coverpoint e { illegal_bins i = {3}; } endgroup
  g1 c1 = new; g2 c2 = new; g3 c3 = new; g4 c4 = new; g5 c5 = new;
  g6 c6 = new; g7 c7 = new; g8 c8 = new; g9 c9 = new; g10 c10 = new;
  int failures;
  task automatic check(string name, real got, real expected);
    if (got < expected - 0.001 || got > expected + 0.001) begin
      $display("FAIL %s = %f, expected %f", name, got, expected);
      failures++;
    end
  endtask
  initial begin
    a = 0; c1.sample(); a = 1; c1.sample();
    for (int i = 0; i < 4; i++) begin b = i; c2.sample(); end
    c = GREEN; c3.sample();
    s = -4; c4.sample(); s = 3; c4.sample();
    d = 3; c5.sample();
    e = 1; c6.sample(); e = 0; c6.sample();
    en = 0; a = 2; c7.sample();
    a = 1; f = 1; c8.sample();
    e = 1; c10.sample();
    check("g1", c1.get_inst_coverage(), 50.0);
    check("g2", c2.get_inst_coverage(), 1.5625);
    check("g3", c3.get_inst_coverage(), 100.0 / 3.0);
    check("g4", c4.get_inst_coverage(), 25.0);
    check("g5", c5.get_inst_coverage(), 100.0 / 3.0);
    check("g6", c6.get_inst_coverage(), 100.0 / 3.0);
    check("g7", c7.get_inst_coverage(), 12.5);
    check("g7.pa", c7.pa.get_inst_coverage(), 25.0);
    check("g7.pf", c7.pf.get_inst_coverage(), 0.0);
    check("g8", c8.get_inst_coverage(), 87.5 / 3.0);
    check("g8.x", c8.x.get_inst_coverage(), 12.5);
    check("g9", c9.get_inst_coverage(), 0.0);
    check("g10", c10.get_inst_coverage(), 100.0 / 3.0);
    if (failures == 0)
      $display("PASS");
  end
endmodule


// ==== sv_covergroup_automatic_bins_edges ====
// IEEE 1800-2023 19.5.3, 19.5.5, 19.6.1.1, 19.7: automatic bins at the edges.
// The bins divide every value of the type; ignored and illegal values are
// then taken out of them and a bin left with none is not made. Every
// expected value was checked on Vivado xsim 2025.2.1.
//   h2 64-bit unsigned, 0, 2^63 and 2^64-1 sampled: 3 of 64 = 4.6875
//   h3 ignore {7,8} and a transition ignore bin, 0 and 200 sampled: 2 of 64
//   m1 wildcard ignore 4'b1??? (8..15): bins 0..7, 0, 3, 7 sampled: 37.5
//   m2 8-bit, [0:127] ignored: 64 bins of 4, 32 left; 128 sampled: 3.125
//   m5 2-bit, ignore {4} (no such value): 4 bins, 0 sampled: 25
//   m3 int formal of `with function sample`: 64 bins; 5 and -5: 3.125
//   h1 64 x 64 x 64 cross, two tuples sampled: 2 of 262144; group 2.3439
//   x1 bins {1,2,3} and {10}, cross bin binsof(ca) intersect {1}: a sample of
//      3 is in the selected bin: 1 of 2 = 50
//   x2 automatic [4:7], binsof(ca) intersect {5}, 6 sampled: 1 of 64
//   l1 coverpoint auto_bin_max 4 on 8 bits, 0 and 200 sampled: 50
module sv_covergroup_automatic_bins_edges;
  bit [63:0] a64; bit [7:0] t; bit [3:0] w; bit [7:0] g; bit [1:0] o;
  bit [7:0] p, q, r; bit [7:0] xa, xb; bit [7:0] v;
  covergroup ch2; coverpoint a64; endgroup
  covergroup ch3; coverpoint t { ignore_bins v = {7,8}; ignore_bins tr = (1=>3=>5); } endgroup
  covergroup cm1; coverpoint w { wildcard ignore_bins i = {4'b1???}; } endgroup
  covergroup cm2; coverpoint g { ignore_bins i = {[0:127]}; } endgroup
  covergroup cm5; coverpoint o { ignore_bins i = {4}; } endgroup
  covergroup cm3 with function sample(int x); coverpoint x; endgroup
  covergroup ch1; cp : coverpoint p; cq : coverpoint q; cr : coverpoint r; x : cross cp, cq, cr; endgroup
  covergroup cx1; ca : coverpoint xa { bins lo = {1,2,3}; bins hi = {10}; } cb : coverpoint xb { bins one = {0}; }
    x : cross ca, cb { bins sel = binsof(ca) intersect {1}; } endgroup
  covergroup cx2; ca : coverpoint xa; cb : coverpoint xb { bins one = {0}; }
    x : cross ca, cb { bins sel = binsof(ca) intersect {5}; } endgroup
  covergroup cl1; cp : coverpoint v { option.auto_bin_max = 4; } endgroup
  ch2 h2 = new; ch3 h3 = new; cm1 m1 = new; cm2 m2 = new; cm5 m5 = new; cm3 m3 = new;
  ch1 h1 = new; cx1 x1 = new; cx2 x2 = new; cl1 l1 = new;
  int failures;
  task automatic check(string name, real got, real expected);
    if (got < expected - 0.0001 || got > expected + 0.0001) begin
      $display("FAIL %s = %f, expected %f", name, got, expected);
      failures++;
    end
  endtask
  initial begin
    a64 = 64'hFFFF_FFFF_FFFF_FFFF; h2.sample(); a64 = 64'h8000_0000_0000_0000; h2.sample(); a64 = 0; h2.sample();
    t = 0; h3.sample(); t = 200; h3.sample();
    w = 0; m1.sample(); w = 3; m1.sample(); w = 7; m1.sample();
    g = 128; m2.sample();
    o = 0; m5.sample();
    m3.sample(5); m3.sample(-5);
    p = 1; q = 2; r = 3; h1.sample(); p = 200; q = 100; r = 50; h1.sample();
    xa = 3; xb = 0; x1.sample();
    xa = 6; xb = 0; x2.sample();
    v = 0; l1.sample(); v = 200; l1.sample();
    check("h2", h2.get_inst_coverage(), 4.6875);
    check("h3", h3.get_inst_coverage(), 3.125);
    check("m1", m1.get_inst_coverage(), 37.5);
    check("m2", m2.get_inst_coverage(), 3.125);
    check("m5", m5.get_inst_coverage(), 25.0);
    check("m3", m3.get_inst_coverage(), 3.125);
    check("h1.x", h1.x.get_inst_coverage(), 200.0 / 262144.0);
    check("h1", h1.get_inst_coverage(), (3.125 * 3.0 + 200.0 / 262144.0) / 4.0);
    check("x1.x", x1.x.get_inst_coverage(), 50.0);
    check("x2.x", x2.x.get_inst_coverage(), 100.0 / 64.0);
    check("l1", l1.get_inst_coverage(), 50.0);
    if (failures == 0)
      $display("PASS");
  end
endmodule


// ==== sv_covergroup_expressions ====
// IEEE 1800-2023 19.3, 19.5, 19.6, 19.8: a coverpoint, an `iff` guard, a
// formal and a sampling event are expressions of the covergroup's scope like
// any others. A guard reads its own variables, not the coverpoint's value; a
// value formal of the constructor keeps the value `new` gave it and a `ref`
// formal follows its variable; a sample formal has its declared type and
// default; the names where sample() is called do not hide the covergroup's.
// A subprogram that samples may be called from another unit: it samples the
// covergroup of its own instance (25.7, 25.9). A false guard of a transition
// bin stops its count, not the transition (19.5.1).
interface sv_covergroup_expressions_bus;
  logic [1:0] op;
  covergroup cg; c: coverpoint op; endgroup
  covergroup cg_value with function sample(bit [1:0] value);
    c: coverpoint value;
  endgroup
  cg g = new;
  cg_value v = new;
  function void sample_both(bit [1:0] value); op = value; g.sample(); v.sample(value); endfunction
  task sample_op(); g.sample(); endtask
  real of_op, of_value;
  function void read(); of_op = g.c.get_inst_coverage(); of_value = v.c.get_inst_coverage(); endfunction
endinterface
module sv_covergroup_expressions;
  typedef enum bit [1:0] { IDLE, RUN } state_t;
  localparam int LIMIT = 7;
  state_t state;
  int a, other, bound = 5;
  int list[4];
  bit p, q, en, first, second, clk;
  byte s;
  struct packed { bit [3:0] h, l; } r;
  int failures;

  function automatic bit above(int value);
    return value > 2;
  endfunction

  covergroup cg_guard;
    c: coverpoint a iff (other == LIMIT) { bins b[] = {[0:3]}; }
  endgroup
  covergroup cg_bins;
    c: coverpoint a {
      bins x = {1} iff (first);
      bins y = {2} iff (second);
      bins z[] = {[3:4]} iff (first & second);
    }
  endgroup
  covergroup cg_cross;
    cp: coverpoint p;
    cq: coverpoint q;
    x: cross cp, cq iff (en);
  endgroup
  covergroup cg_formals(ref int follows, input int kept);
    c: coverpoint follows iff (follows < kept) { bins b[] = {[0:9]}; }
  endgroup
  covergroup cg_sample with function sample(bit [2:0] value, bit ok = 1);
    c: coverpoint value iff (ok) { bins b[] = {[0:3]}; }
    d: coverpoint value + 4'd1 { bins b[] = {[0:3]}; }
  endgroup
  covergroup cg_event @(posedge clk iff en);
    c: coverpoint a[1:0];
    d: coverpoint s iff (s < 0) { bins n[] = {-2, -1}; bins p = {1}; }
  endgroup
  covergroup cg_steps;
    c: coverpoint a { bins t = (1 => 2) iff (en); }
  endgroup
  covergroup cg_forms;
    c: coverpoint a iff (state == RUN) { bins b[] = {[0:3]}; }
    d: coverpoint r.h iff (above(a)) { bins b[] = {[0:3]}; }
    e: coverpoint list[2] iff (!(a inside {[0:1]})) { bins b[] = {[0:3]}; }
    f: coverpoint int'(s) * 2 { bins b[] = {[0:3]}; }
  endgroup

  cg_guard guard = new;
  cg_bins bins_of = new;
  cg_cross crossed = new;
  cg_event timed = new;
  cg_formals formals;
  cg_sample sampled;
  cg_forms forms = new;
  cg_steps steps = new;
  cg_steps other_steps = new;
  sv_covergroup_expressions_bus bus();
  sv_covergroup_expressions_bus idle_bus();
  class Driver;
    virtual sv_covergroup_expressions_bus bus;
    task run(); bus.op = 3; bus.sample_op(); endtask
  endclass
  Driver driver;

  function automatic void hidden(int a);
    guard.sample();
  endfunction

  task automatic check(string what, real got, real want);
    if (got != want) begin
      failures++;
      $display("FAIL %s: %f, not %f", what, got, want);
    end
  endtask

  initial begin
    other = LIMIT; a = 1; guard.sample();
    other = 0; a = 2; guard.sample();
    check("a coverpoint guard reads its own variable", guard.c.get_inst_coverage(), 25.0);
    other = LIMIT; a = 3; hidden(0);
    check("a caller's local does not hide the coverpoint's variable", guard.c.get_inst_coverage(), 50.0);

    first = 1; a = 1; bins_of.sample(); a = 2; bins_of.sample(); a = 3; bins_of.sample();
    second = 1; a = 4; bins_of.sample();
    check("each bin has its own guard", bins_of.c.get_inst_coverage(), 50.0);

    p = 0; q = 0; crossed.sample();
    en = 1; p = 1; crossed.sample();
    check("a cross has a guard", crossed.x.get_inst_coverage(), 25.0);
    en = 0;

    formals = new(a, bound);
    bound = 100; a = 3; formals.sample(); a = 7; formals.sample();
    check("a ref formal follows, a value formal is kept", formals.c.get_inst_coverage(), 10.0);

    sampled = new;
    sampled.sample(9); sampled.sample(.ok(0), .value(2));
    check("sample formals have their type and default", sampled.c.get_inst_coverage(), 25.0);
    check("a coverpoint is an expression of the formals", sampled.d.get_inst_coverage(), 50.0);

    a = 1; #1 clk = 1; #1 clk = 0;
    en = 1; a = 6; s = -2; #1 clk = 1; #1 clk = 0;
    a = 2; s = 1; #1 clk = 1; #1;
    check("a sampling event has a guard", timed.c.get_inst_coverage(), 25.0);
    check("a guard compares signed", timed.d.get_inst_coverage(), 100.0 / 3.0);

    r.h = 2; list[2] = 3; a = 1; s = 1; forms.sample();
    state = RUN; a = 3; forms.sample();
    check("a guard names an enumeration value", forms.c.get_inst_coverage(), 25.0);
    check("a guard calls a function", forms.d.get_inst_coverage(), 25.0);
    check("a guard is an inside expression", forms.e.get_inst_coverage(), 25.0);
    check("a coverpoint casts and multiplies", forms.f.get_inst_coverage(), 25.0);

    en = 0; a = 1; steps.sample(); en = 1; a = 2; steps.sample();
    check("a transition starts at a false guard", steps.c.get_inst_coverage(), 100.0);
    en = 1; a = 1; other_steps.sample(); en = 0; a = 5; other_steps.sample();
    en = 1; a = 2; other_steps.sample();
    check("a transition ends at a false guard", other_steps.c.get_inst_coverage(), 0.0);

    bus.sample_both(1); bus.sample_both(2);
    bus.read();
    check("sampled by another unit's function", bus.of_op, 50.0);
    check("sampled with an actual by another unit's function", bus.of_value, 50.0);
    driver = new; driver.bus = bus; driver.run();
    bus.read(); idle_bus.read();
    check("sampled through a virtual interface", bus.of_op, 75.0);
    check("another instance is not sampled", idle_bus.of_op, 0.0);
    if (failures == 0) $display("PASS");
  end
endmodule


// ==== sv_covergroup_instance_per_occurrence ====
// IEEE 1800-2023 19.4, 19.8, 19.11.3: a covergroup variable a module declares
// is one covergroup instance in each occurrence of the module, so
// get_inst_coverage() is that occurrence's, sampled directly or through a
// function of the module. With type_option.merge_instances false (the
// default) the type's coverage is the average of the instances' coverage.
//   a (through the function) covers lo only: 50; b (directly) lo only: 50;
//   g[0].c (in a generate block, through the function) lo and hi: 100.
//   Type coverage (50 + 50 + 100) / 3 = 66.67. Each instance has its own
//   name (19.7 option.name: a unique name per instance when unspecified).
// Vivado xsim 2025.2.1 gives the type coverage 66.67 but 100 from every
// instance's get_inst_coverage() (50 each once g[0].c covers only hi), and
// names every instance "cg": the instance values here are 19.8's.
module sv_covergroup_instance_per_occurrence_leaf (
    input logic [7:0] v, input logic via_function, input logic both);
  logic [7:0] x;
  covergroup cg;
    coverpoint x { bins lo = {[0:127]}; bins hi = {[128:255]}; }
  endgroup
  cg cg_i = new;
  real inst, type_coverage;
  string name;
  function automatic void sample_value(input logic [7:0] value);
    x = value;
    cg_i.sample();
  endfunction
  initial begin
    #1;
    if (via_function) sample_value(v);
    else begin
      x = v;
      cg_i.sample();
    end
    if (both) sample_value(v ^ 8'h80);
    #1;
    inst = cg_i.get_inst_coverage();
    type_coverage = cg::get_coverage();
    name = cg_i.option.name;
  end
endmodule

module sv_covergroup_instance_per_occurrence;
  sv_covergroup_instance_per_occurrence_leaf a (
      .v(8'h12), .via_function(1'b1), .both(1'b0));
  sv_covergroup_instance_per_occurrence_leaf b (
      .v(8'h34), .via_function(1'b0), .both(1'b0));
  for (genvar i = 0; i < 1; i++) begin : g
    sv_covergroup_instance_per_occurrence_leaf c (
        .v(8'h90), .via_function(1'b1), .both(1'b1));
  end
  initial begin
    #3;
    if (a.inst == 50.0 && b.inst == 50.0 && g[0].c.inst == 100.0
        && a.type_coverage > 66.66 && a.type_coverage < 66.67
        && b.type_coverage == a.type_coverage
        && g[0].c.type_coverage == a.type_coverage
        && a.name != b.name && a.name != g[0].c.name
        && b.name != g[0].c.name)
      $display("PASS");
    else
      $display("FAIL a=%f b=%f c=%f type=%f/%f/%f names=%s,%s,%s",
        a.inst, b.inst, g[0].c.inst, a.type_coverage, b.type_coverage,
        g[0].c.type_coverage, a.name, b.name, g[0].c.name);
  end
endmodule


// ==== sv_covergroup_instance_weight ====
// IEEE 1800-2023 19.11.3: with type_option.merge_instances false (the
// default), a covergroup type's coverage is the average of its instances'
// coverage weighted by each instance's option.weight: sum(Wi * Ii) / sum(Wi).
//   heavy (weight 3) covers 2 of 4 bins (50%), light (weight 1) all 4
//   (100%): type coverage (3 * 50 + 1 * 100) / 4 = 62.5. With light's weight
//   then set to 0 only heavy counts: 50.
module sv_covergroup_instance_weight;
  covergroup cg with function sample(input bit [1:0] value);
    value_point: coverpoint value {
      bins values[] = {0, 1, 2, 3};
    }
  endgroup
  cg heavy = new;
  cg light = new;
  real heavy_inst, light_inst, weighted, heavy_only;
  initial begin
    heavy.option.weight = 3;
    light.option.weight = 1;
    heavy.sample(0);
    heavy.sample(1);
    for (int v = 0; v < 4; v++) light.sample(v);
    heavy_inst = heavy.get_inst_coverage();
    light_inst = light.get_inst_coverage();
    weighted = cg::get_coverage();
    light.option.weight = 0;
    heavy_only = cg::get_coverage();
    if (heavy_inst == 50.0 && light_inst == 100.0 && weighted == 62.5
        && heavy_only == 50.0)
      $display("PASS");
    else
      $display("FAIL heavy=%f light=%f weighted=%f heavy_only=%f",
        heavy_inst, light_inst, weighted, heavy_only);
  end
endmodule


// ==== sv_covergroup_item_coverage ====
// IEEE 1800-2023 19.9, 19.11, 19.11.3: get_inst_coverage() of a coverpoint
// or cross is its coverage in one instance; get_coverage() of a coverpoint or
// cross, called through an instance or as cg::item::get_coverage(), is its
// type coverage.
//   g1 samples (0,0) and (1,1): a covers 2 of 2 bins (100%), b 2 of 4 (50%),
//   ab 2 of 2 * 4 = 8 (25%). g2 samples (0,2): a 50%, b 25%, ab 12.5%.
//   Unmerged (19.11.3), an item's type coverage is its coverage in each
//   instance weighted by its option.weight there: a (100 + 50) / 2 = 75,
//   b (50 + 25) / 2 = 37.5, ab (25 + 12.5) / 2 = 18.75. With g2.a's
//   option.weight 3: a (1 * 100 + 3 * 50) / 4 = 62.5.
//   Merged (type_option.merge_instances = 1), an item's type coverage is its
//   coverage in the union of the instances: m1 and m2 sample as g1 and g2,
//   so ab covers (0,0), (1,1) and (0,2), 3 of 8: 37.5; a 100%.
module sv_covergroup_item_coverage;
  covergroup cg with function sample(input bit [1:0] x, input bit [1:0] y);
    a: coverpoint x { bins lo = {0}; bins hi = {1}; }
    b: coverpoint y { bins v[] = {0, 1, 2, 3}; }
    ab: cross a, b;
  endgroup
  covergroup cm with function sample(input bit [1:0] x, input bit [1:0] y);
    type_option.merge_instances = 1;
    a: coverpoint x { bins lo = {0}; bins hi = {1}; }
    b: coverpoint y { bins v[] = {0, 1, 2, 3}; }
    ab: cross a, b;
  endgroup
  cg g1 = new;
  cg g2 = new;
  cm m1 = new;
  cm m2 = new;
  real g1a, g1b, g1ab, g2a, g2ab;
  real ta, tb, tab, ta_inst, ta_weighted, ma, mab;
  initial begin
    g1.sample(0, 0);
    g1.sample(1, 1);
    g2.sample(0, 2);
    m1.sample(0, 0);
    m1.sample(1, 1);
    m2.sample(0, 2);
    g1a = g1.a.get_inst_coverage();
    g1b = g1.b.get_inst_coverage();
    g1ab = g1.ab.get_inst_coverage();
    g2a = g2.a.get_inst_coverage();
    g2ab = g2.ab.get_inst_coverage();
    ta = cg::a::get_coverage();
    tb = cg::b::get_coverage();
    tab = cg::ab::get_coverage();
    ta_inst = g1.a.get_coverage();
    g2.a.option.weight = 3;
    ta_weighted = cg::a::get_coverage();
    ma = cm::a::get_coverage();
    mab = m1.ab.get_coverage();
    if (g1a == 100.0 && g1b == 50.0 && g1ab == 25.0 && g2a == 50.0
        && g2ab == 12.5 && ta == 75.0 && tb == 37.5 && tab == 18.75
        && ta_inst == 75.0 && ta_weighted == 62.5 && ma == 100.0
        && mab == 37.5)
      $display("PASS");
    else
      $display("FAIL g1=%f/%f/%f g2=%f/%f type=%f/%f/%f/%f/%f merged=%f/%f",
        g1a, g1b, g1ab, g2a, g2ab, ta, tb, tab, ta_inst, ta_weighted, ma,
        mab);
  end
endmodule


// ==== sv_covergroup_option_function_value ====
// IEEE 1800-2023 19.7: an instance option assigned in the covergroup
// definition takes the value of its expression when the instance is
// constructed; the expression can call a function and reference the
// covergroup's formal arguments.
//   a = new(1): option.weight = twice(1) = 2, cp's at_least = twice(1) = 2.
//   b = new(3): option.weight = 6, at_least 2. a samples 0, 0, 1: only bin 0
//   reaches 2 hits, 1 of 4 bins (25%). b samples every value twice: 100%.
//   Type coverage (19.11.3): (2 * 25 + 6 * 100) / (2 + 6) = 81.25.
module sv_covergroup_option_function_value;
  function automatic int twice(int value);
    return 2 * value;
  endfunction
  covergroup cg(int w) with function sample(input bit [1:0] value);
    option.weight = twice(w);
    cp: coverpoint value {
      option.at_least = twice(1);
      bins values[] = {0, 1, 2, 3};
    }
  endgroup
  cg a = new(1);
  cg b = new(3);
  int a_weight, b_weight, at_least;
  real a_coverage, b_coverage, type_coverage;
  initial begin
    a.sample(0);
    a.sample(0);
    a.sample(1);
    for (int v = 0; v < 8; v++) b.sample(v % 4);
    a_weight = a.option.weight;
    b_weight = b.option.weight;
    at_least = a.cp.option.at_least;
    a_coverage = a.get_inst_coverage();
    b_coverage = b.get_inst_coverage();
    type_coverage = cg::get_coverage();
    if (a_weight == 2 && b_weight == 6 && at_least == 2 && a_coverage == 25.0
        && b_coverage == 100.0 && type_coverage == 81.25)
      $display("PASS");
    else
      $display("FAIL weights=%0d/%0d at_least=%0d a=%f b=%f type=%f",
        a_weight, b_weight, at_least, a_coverage, b_coverage, type_coverage);
  end
endmodule


// ==== sv_covergroup_option_nonblocking ====
// IEEE 1800-2023 10.4.2, 4.4.2.6, 19.7, 19.7.1: a nonblocking assignment to
// a covergroup option evaluates its value when the statement executes and
// sets the option in the NBA region, after the active and inactive regions
// of the time slot.
//   heavy covers 2 of 4 bins (50%), light all 4 (100%). Before the NBA
//   region both weigh 1: type coverage (50 + 100) / 2 = 75 (19.11.3). After
//   heavy.option.weight <= 3: (3 * 50 + 1 * 100) / 4 = 62.5. The type goal
//   written nonblocking reads 100 until the NBA region, then 50, and does
//   not scale the coverage (19.11).
module sv_covergroup_option_nonblocking;
  covergroup cg with function sample(input bit [1:0] value);
    value_point: coverpoint value {
      bins values[] = {0, 1, 2, 3};
    }
  endgroup
  cg heavy = new;
  cg light = new;
  int weight_value;
  int before_value, inactive, after;
  int goal_before, goal_after;
  real early, late;
  initial begin
    heavy.sample(0);
    heavy.sample(1);
    for (int v = 0; v < 4; v++) light.sample(v);
    weight_value = 3;
    heavy.option.weight <= weight_value;
    cg::type_option.goal <= 50;
    weight_value = 7;
    before_value = heavy.option.weight;
    goal_before = cg::type_option.goal;
    early = cg::get_coverage();
    #0;
    inactive = heavy.option.weight;
    #1;
    after = heavy.option.weight;
    goal_after = cg::type_option.goal;
    late = cg::get_coverage();
    if (before_value == 1 && inactive == 1 && after == 3 && goal_before == 100
        && goal_after == 50 && early == 75.0 && late == 62.5)
      $display("PASS");
    else
      $display("FAIL before_value=%0d inactive=%0d after=%0d goal=%0d/%0d early=%f late=%f",
        before_value, inactive, after, goal_before, goal_after, early, late);
  end
endmodule


// ==== sv_covergroup_sample_times ====
// IEEE 1800-2023 19.3, 4.4.2: a covergroup samples at the instant of its
// clocking event or of the call of sample(), before the nonblocking
// assignments of that time step. `stamp` counts the even time steps and the
// clock changes at odd ones, so a sample at any other step hits a bin of
// `late`, and one after the NBA region a wrong bin of `count`.
//   posedge at 3, 7, 11: stamp 1, 3, 5, count 0, 1, 2.
//   negedge at 5, 9, 13: stamp 2, 4, 6, count 1, 2, 3.
module sv_covergroup_sample_times;
  bit clk;
  int stamp, count;
  covergroup cg_event @(posedge clk);
    at: coverpoint stamp { bins b[] = {1, 3, 5}; }
    late: coverpoint stamp { bins b[] = {0, 2, 4, [6:15]}; }
    value: coverpoint count { bins b[] = {[0:2]}; }
    next: coverpoint count { bins b[] = {[3:15]}; }
  endgroup
  covergroup cg_call;
    at: coverpoint stamp { bins b[] = {2, 4, 6}; }
    late: coverpoint stamp { bins b[] = {[0:1], 3, 5, [7:15]}; }
    value: coverpoint count { bins b[] = {[1:3]}; }
    next: coverpoint count { bins b[] = {0, [4:15]}; }
  endgroup
  cg_event on_event = new;
  cg_call on_call = new;
  initial repeat (8) #2 stamp++;
  initial begin
    #3 clk = 1;
    repeat (5) #2 clk = !clk;
  end
  always @(posedge clk) count <= count + 1;
  always @(negedge clk) on_call.sample();
  int failures;
  task automatic check(string what, real got, real want);
    if (got != want) begin
      failures++;
      $display("FAIL %s: %f, not %f", what, got, want);
    end
  endtask
  initial begin
    #20;
    check("an event samples at its time", on_event.at.get_inst_coverage(), 100.0);
    check("an event samples at no other time", on_event.late.get_inst_coverage(), 0.0);
    check("an event samples before the NBA region", on_event.value.get_inst_coverage(), 100.0);
    check("an event samples no later value", on_event.next.get_inst_coverage(), 0.0);
    check("a call samples at its time", on_call.at.get_inst_coverage(), 100.0);
    check("a call samples at no other time", on_call.late.get_inst_coverage(), 0.0);
    check("a call samples the value of its time", on_call.value.get_inst_coverage(), 100.0);
    check("a call samples no other value", on_call.next.get_inst_coverage(), 0.0);
    if (failures == 0) $display("PASS");
  end
endmodule

// ==== sv_covergroup_class_objects ====
// A covergroup of a class (IEEE 1800-2023 19.4): `new` in the constructor
// makes one covergroup object for each class object, and each specialization
// of a parameterized class has a covergroup type of its own (8.25).
module sv_covergroup_class_objects;
  class packet #(int W = 2);
    bit [W-1:0] value;
    covergroup cg(int weight_c);
      option.per_instance = 1;
      c: coverpoint value { option.weight = weight_c; }
      zero: coverpoint value { bins z = {0}; }
    endgroup
    function new(int weight_c = 1); cg = new(weight_c); endfunction
    function void put(int v); value = v; cg.sample(); endfunction
    function void hold(bit on); if (on) cg.stop(); else cg.start(); endfunction
    function int goal_of(); return cg.option.goal; endfunction
  endclass
  class later; bit v; covergroup cg; c: coverpoint v; endgroup
    function new(bit made); if (made) cg = new; endfunction
  endclass
  typedef packet #(2) two_t;
  two_t a, b, same, q[$];
  packet #(3) wide;
  later none, some;
  int failures;
  task automatic check(string what, real got, real want);
    if (got != want) begin
      failures++;
      $display("FAIL %s: %f, not %f", what, got, want);
    end
  endtask
  initial begin
    a = new(3);
    b = new;
    wide = new;
    a.put(1);                                       // c 1/4, zero 0
    check("a constructor formal weights the object's item", a.cg.get_inst_coverage(), 18.75);
    check("an object starts without samples", b.cg.get_inst_coverage(), 0.0);
    b.put(0);                                       // c 1/4, zero 1/1
    check("each object keeps its own samples", a.cg.get_inst_coverage(), 18.75);
    check("another object's weights are its own", b.cg.get_inst_coverage(), 62.5);
    same = a;
    same.value = 2;
    same.cg.sample();                               // a: c 2/4
    check("a handle samples the object it names", a.cg.c.get_inst_coverage(), 50.0);
    q.push_back(b);
    q.push_back(a);
    check("a queue element's covergroup", q[1].cg.c.get_inst_coverage(), 50.0);
    // Weighted by option.weight in each object (19.11.3): (3 * 50 + 25) / 4.
    check("an item of the type is the average of the objects", two_t::cg::c::get_coverage(), 43.75);
    wide.put(5);
    check("a specialization has its own bins", wide.cg.c.get_inst_coverage(), 12.5);
    check("a specialization has its own type", wide.cg.c.get_coverage(), 12.5);
    check("another specialization's type is unchanged", a.cg.c.get_coverage(), 43.75);
    a.hold(1);
    a.put(3);
    check("stop() ends the object's samples", a.cg.c.get_inst_coverage(), 50.0);
    b.put(3);
    check("stop() of one object leaves the others", b.cg.c.get_inst_coverage(), 50.0);
    a.hold(0);
    a.put(3);
    check("start() resumes them", a.cg.c.get_inst_coverage(), 75.0);
    a.cg.option.goal = 70;
    q[0].cg.c.option.weight = 3;                    // (3 * 50 + 100) / 4
    check("an option is read in a method", a.goal_of(), 70.0);
    same = new a;
    check("a shallow copy has no covergroup (8.12)", same.cg == null, 1.0);
    check("a shallow copy leaves the original's covergroup", a.cg.c.get_inst_coverage(), 75.0);
    none = new(0);
    check("a query of the alternative not chosen is not made (11.4.11)",
      none.cg != null ? none.cg.get_inst_coverage() : -1.0, -1.0);
    check("an option is the object's own", b.goal_of(), 100.0);
    check("an item option assigned to an object", b.cg.get_inst_coverage(), 62.5);
    a.cg.option.name = "first";
    b.cg.option.name = {"sec", "ond"};
    if (a.cg.option.name != "first" || b.cg.option.name != "second") begin
      failures++;
      $display("FAIL an object's name: %s %s", a.cg.option.name, b.cg.option.name);
    end
    none = new(0);
    some = new(1);
    check("a covergroup not constructed is null", none.cg == null, 1.0);
    check("a constructed one is not", some.cg != null, 1.0);
    if (failures == 0) $display("PASS");
  end
endmodule

// ==== sv_covergroup_construction_options ====
// An option of a covergroup's definition may depend on a constructor formal
// or a parameter: it is evaluated at construction, and for all options but
// weight, goal, comment and per_instance the covergroup's value is the
// default of its items (IEEE 1800-2023 19.7).
module sv_covergroup_construction_options_unit #(int BINS = 64)(output real got);
  bit [3:0] v = 1;
  covergroup cg;
    option.auto_bin_max = BINS;
    c: coverpoint v;
  endgroup
  cg g = new;
  initial begin
    g.sample();
    got = g.get_inst_coverage();
  end
endmodule
module sv_covergroup_construction_options;
  bit [3:0] v;
  covergroup cg(int hits, int bins_of);
    option.at_least = hits;
    option.auto_bin_max = bins_of;
    c: coverpoint v;
    own: coverpoint v { option.at_least = 1; option.auto_bin_max = 4; }
  endgroup
  cg one = new(1, 2);
  cg two = new(2, 8);
  real by_parameter;
  sv_covergroup_construction_options_unit #(2) unit(by_parameter);
  int failures;
  task automatic check(string what, real got, real want);
    if (got != want) begin
      failures++;
      $display("FAIL %s: %f, not %f", what, got, want);
    end
  endtask
  initial begin
    v = 1;
    one.sample();
    two.sample();
    check("auto_bin_max of a constructor formal", one.c.get_inst_coverage(), 50.0);
    check("at_least of a constructor formal, one hit", two.c.get_inst_coverage(), 0.0);
    check("an item's own options", two.own.get_inst_coverage(), 25.0);
    two.sample();
    check("at_least of a constructor formal, two hits", two.c.get_inst_coverage(), 12.5);
    check("the item reads the covergroup's at_least", two.c.option.at_least, 2.0);
    check("the item reads its own at_least", two.own.option.at_least, 1.0);
    #1 check("auto_bin_max of a parameter", by_parameter, 50.0);
    if (failures == 0) $display("PASS");
  end
endmodule

// ==== sv_class_virtual_parameterized ====
// A virtual method called through a base class handle runs the override of
// the object's class with that class's own parameter values, for a task as
// for a function, for several specializations of one class, for a class whose
// base is a specialization (declared before or after it is first needed) and
// for `super` (IEEE 1800-2023 8.15, 8.20, 8.25).
package sv_class_virtual_parameterized_classes;
  string log;
  virtual class root;
    pure virtual task go(int k);
    pure virtual function void fn();
  endclass
  class wide #(int W = 1, type T = byte) extends root;
    T last;
    virtual task go(int k);
      last = k;
      log = {log, $sformatf("W%0d:%0d ", W, last)};
    endtask
    virtual function void fn();
      log = {log, $sformatf("w%0d:%0d ", W, $bits(T))};
    endfunction
  endclass
  class derived #(int K = 1) extends wide #(K + 10, shortint);
    virtual task go(int k);
      log = {log, $sformatf("D%0d ", K)};
    endtask
    virtual function void fn();
      log = {log, $sformatf("d%0d ", K)};
    endfunction
  endclass
  class with_super #(int K = 1) extends wide #(K + 20, int);
    virtual task go(int k);
      super.go(k);
      log = {log, $sformatf("S%0d ", K)};
    endtask
    virtual function void fn();
      super.fn();
      log = {log, $sformatf("s%0d ", K)};
    endfunction
  endclass
  class plain extends wide #(7, int);
    virtual task go(int k);
      super.go(k + 1);
    endtask
  endclass
endpackage
module sv_class_virtual_parameterized;
  import sv_class_virtual_parameterized_classes::*;
  int failures;
  task automatic check(string what, root object, string want);
    log = "";
    object.go(70000);
    object.fn();
    if (log != want) begin
      failures++;
      $display("FAIL %s: '%s', not '%s'", what, log, want);
    end
  endtask
  initial begin
    automatic wide #() w1 = new;
    automatic wide #(2) w2 = new;
    automatic wide #(3, int) w3 = new;
    automatic derived #(3) d3 = new;
    automatic derived #(4) d4 = new;
    automatic with_super #(5) s5 = new;
    automatic with_super #(6) s6 = new;
    automatic plain p = new;
    check("the default specialization", w1, "W1:112 w1:8 ");
    check("a value parameter", w2, "W2:112 w2:8 ");
    check("a type parameter", w3, "W3:70000 w3:32 ");
    check("one of two classes with a specialization as base", d3, "D3 d3 ");
    check("the other", d4, "D4 d4 ");
    check("super of a parameterized class", s5, "W25:70000 S5 w25:32 s5 ");
    check("super of its other specialization", s6, "W26:70000 S6 w26:32 s6 ");
    check("a class without parameters of its own", p, "W7:70001 w7:32 ");
    if (failures == 0) $display("PASS");
  end
endmodule
