// fsim: top=sv_class_instance_type_parameter_actual
// SPDX-License-Identifier: Apache-2.0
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
