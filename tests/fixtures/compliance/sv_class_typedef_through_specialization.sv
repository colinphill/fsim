// fsim: top=sv_class_typedef_through_specialization
// SPDX-License-Identifier: Apache-2.0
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
