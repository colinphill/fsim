// fsim: top=sv_type_parameter_dependent_class_actual_20261125
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.25.1, 6.20.3, 7.2.1: a class type actual written as
// the dependent name `V::t`, V a type parameter bound to a class
// specialization, is the typedef t of that specialization, in the module
// instance (`E #(V::t)` in module m) and in a class specialization
// (`E #(V::t)` in class C). W#(U)::t renames U [1:0]: E's v is 2 * $bits(U)
// bits wide, and E #(W#(logic [7:0])::t) is E #(logic [1:0][7:0]) wherever it
// is written, one specialization whose static property counts the objects
// made in module bm and class specialization cb. WS#(U)::t is a packed
// structure { U a; U b; } of each specialization: its members follow U (E's
// v is 2 * $bits(U) bits wide), and WS#(byte)::t and WS#(bit [7:0])::t are
// distinct types of the same width (signed and unsigned members), so
// E #(V::t) of each module instance ms is a specialization of its own whose
// static property counts one object. A value actual reading a module parameter
// (EN #(N + 1)) folds in its instance, whose static property counts the
// N objects that instance makes. Values checked on Vivado xsim
// 2025.2.1.
class W #(type U = int);
  typedef U [1:0] t;
endclass

class WS #(type U = int);
  typedef struct packed { U a; U b; } t;
endclass

class E #(type T = bit);
  static int made;
  T v;
  function new();
    made++;
  endfunction
  function int bits();
    return $bits(v);
  endfunction
endclass

class EN #(int N = 1);
  static int made;
  bit [N-1:0] v;
  function new();
    made++;
  endfunction
  function int bits();
    return $bits(v);
  endfunction
endclass

module sv_type_parameter_dependent_class_actual_m #(
    type V = W#(logic [3:0])) (output int object_bits);
  E #(V::t) e;
  initial begin
    e = new;
    object_bits = e.bits();
  end
endmodule

module sv_type_parameter_dependent_class_actual_mv #(int N = 3) (
    output int object_bits, output int made);
  EN #(N + 1) e;
  initial begin
    repeat (N) e = new;
    object_bits = e.bits();
    #1;
    made = e.made;
  end
endmodule

class C #(type V = W#(logic [3:0]));
  E #(V::t) e;
  function int f();
    e = new;
    return e.bits();
  endfunction
endclass

module sv_type_parameter_dependent_class_actual_ms #(
    type V = WS#(logic [3:0])) (output int object_bits, output int made);
  E #(V::t) e;
  initial begin
    e = new;
    object_bits = e.bits();
    #1;
    made = e.made;
  end
endmodule

module sv_type_parameter_dependent_class_actual_20261125;
  int d, b, l, n4, n9, m4, m9, sd, md, sb, mbs, su, mbu, c1, c2;
  int made_b, made_l;
  sv_type_parameter_dependent_class_actual_m dm (d);
  sv_type_parameter_dependent_class_actual_m #(W#(logic [7:0])) bm (b);
  sv_type_parameter_dependent_class_actual_m #(.V(W#(logic [2:0]))) lm (l);
  sv_type_parameter_dependent_class_actual_mv v4 (n4, m4);
  sv_type_parameter_dependent_class_actual_mv #(8) v9 (n9, m9);
  sv_type_parameter_dependent_class_actual_ms sm (sd, md);
  sv_type_parameter_dependent_class_actual_ms #(WS#(byte)) sbyte (sb, mbs);
  sv_type_parameter_dependent_class_actual_ms #(WS#(bit [7:0])) sbit (su,
    mbu);
  C #(W#(logic [7:0])) cb;
  C #(W#(logic [4:0])) cl;
  initial begin
    #2;
    cb = new;
    cl = new;
    c1 = cb.f();
    c2 = cl.f();
    made_b = E#(logic [1:0][7:0])::made;
    made_l = E#(logic [1:0][4:0])::made;
    if (d == 8 && b == 16 && l == 6 && n4 == 4 && n9 == 9 && m4 == 3
        && m9 == 8 && sd == 8
        && md == 1 && sb == 16 && mbs == 1 && su == 16 && mbu == 1
        && c1 == 16 && c2 == 10 && made_b == 2 && made_l == 1)
      $display("PASS");
    else
      $display("FAIL d=%0d b=%0d l=%0d n4=%0d n9=%0d m4=%0d m9=%0d sd=%0d md=%0d sb=%0d mbs=%0d su=%0d mbu=%0d c1=%0d c2=%0d made_b=%0d made_l=%0d",
        d, b, l, n4, n9, m4, m9, sd, md, sb, mbs, su, mbu, c1, c2, made_b,
        made_l);
  end
endmodule
