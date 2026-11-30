// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23, 8.11, 8.25: in a non-static method, type(this) is the
// class handle type of the enclosing class's specialization: Box #(8) and
// Box #() (W = 4) each see their own W through it, a class without
// parameters its one class, and a method inherited from Box keeps Box's
// specialization in a derived object (F-K-SV58, owner Q-m45-24/26). Vivado
// xsim 2025.2.1 stops with SIGSEGV on type(this), so the values are the
// LRM's.
class Box #(int W = 4, type T = bit);
  bit [W-1:0] v;
  T flag;
  function int width();
    var type(this) self = this;
    return $bits(self.v) * 10 + $bits(self.flag);
  endfunction
  function bit same(Box #(W, T) other);
    var type(this) mine;
    mine = other;
    return mine == other;
  endfunction
endclass
class Wide extends Box #(16, logic [1:0]);
endclass
class Plain;
  int k = 7;
  function int get();
    var type(this) self;
    self = this;
    return self.k;
  endfunction
endclass
module top;
  int failures;
  Box #(8) b = new;
  Box #() d = new;
  Wide w = new;
  Plain p = new;
  initial begin
    if (b.width() != 81) failures++;
    if (d.width() != 41) failures++;
    if (w.width() != 162) failures++;
    if (!b.same(b)) failures++;
    if (p.get() != 7) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
