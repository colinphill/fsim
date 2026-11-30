// fsim: top=m45_sv_class_dependent_member_select
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.4, 7.2, 13.4, 12.7.3: a member selected from a
// value whose type a specialization decides is the member of the type
// that specialization binds: a property typed by a class type parameter
// (`e.v.a`, a structure; `en.v.id`, a class), a method result of that
// type (`en.get().id`), a member through a module's own type parameter
// (`E#(T) e; e.v.a`), a member inside the generic class's own method
// (`t.id`), a foreach loop variable over a class-indexed associative array
// (`k.id`), and `new` assigned to such a property (8.7: the target's
// class). The top module's own `V` (a typedef of another class) does not
// decide what `en.v = new(9)` constructs: the target's type does (8.7).
// Values verified on Vivado xsim 2025.2.1.
typedef struct { int a; byte b; } dms_u_t;
typedef struct packed { logic [3:0] a; logic [7:0] b; } dms_s_t;
class dms_node;
  int id;
  function new(int i = 0); id = i; endfunction
endclass
class dms_decoy;
  int id = 99;
  function new(int i = 0); endfunction
endclass
class dms_e #(type V = int);
  V v;
  function V get(); return v; endfunction
endclass
class dms_w #(type T = dms_node);
  T t;
  function int f(); return t.id; endfunction
endclass
class dms_holder;
  int m[dms_node];
endclass
module dms_inner #(type T = int) (output int r);
  dms_e #(T) e;
  initial begin
    e = new;
    e.v.a = 41;
    e.v.b = 2;
    r = e.v.a + e.v.b;
  end
endmodule
module m45_sv_class_dependent_member_select;
  typedef dms_decoy V;
  dms_e #(dms_u_t) e;
  dms_e #(dms_s_t) es;
  dms_e #(dms_node) en;
  dms_w #() w;
  dms_holder h;
  int inner_r, sum, keyed;
  dms_inner #(dms_u_t) inner (inner_r);
  initial begin
    e = new; es = new; en = new; w = new; h = new;
    e.v.a = 7;
    e.v.b = 3;
    es.v.a = 4'h5;
    es.v.b = 8'h3c;
    en.v = new(9);
    w.t = new(13);
    h.m[en.v] = 5;
    h.m[w.t] = 6;
    en.v.id++;
    // The order of a class index is unspecified (7.8.4): an order-free sum.
    foreach (h.m[k]) keyed += k.id * h.m[k];
    sum = e.v.a + e.v.b + en.v.id + en.get().id + w.f();
    #1;
    if (e.v.a == 7 && e.v.b == 3 && es.v == 12'h53c && es.v.a == 4'h5
        && en.v.id == 10 && en.get().id == 10 && w.f() == 13
        && sum == 43 && inner_r == 43 && keyed == 128)
      $display("PASS");
    else
      $display("FAIL e.v.a=%0d e.v.b=%0d es.v=%h en.v.id=%0d get=%0d f=%0d sum=%0d inner=%0d keyed=%0d",
        e.v.a, e.v.b, es.v, en.v.id, en.get().id, w.f(), sum, inner_r, keyed);
  end
endmodule
