// fsim: top=be_sv_enclosing_class_scoped_type
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.23 and 8.25.1: inside class W, `W::T` written with the
// class's unadorned name names T of the current specialization, as though
// written inside W. In W#(byte), `W::T v` is a byte: v = 5 and
// $bits(W::T) == 8. (Vivado xsim 2025.2.1 prints "5 8".)
class W #(type T = int);
  function string show();
    W::T v;
    v = 5;
    return $sformatf("%0d %0d", v, $bits(W::T));
  endfunction
endclass

module be_sv_enclosing_class_scoped_type;
  W #(byte) w;
  initial begin
    w = new;
    if (w.show() == "5 8") $display("PASS");
    else $display("FAIL %s", w.show());
  end
endmodule
