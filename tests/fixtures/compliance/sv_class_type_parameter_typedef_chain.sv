// fsim: top=sv_class_type_parameter_typedef_chain
// SPDX-License-Identifier: Apache-2.0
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
