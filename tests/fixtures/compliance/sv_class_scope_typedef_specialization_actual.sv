// fsim: top=sv_class_scope_typedef_specialization_actual
// SPDX-License-Identifier: Apache-2.0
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
