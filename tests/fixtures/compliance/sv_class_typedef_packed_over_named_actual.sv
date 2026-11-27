// fsim: top=sv_class_typedef_packed_over_named_actual
// SPDX-License-Identifier: Apache-2.0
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
