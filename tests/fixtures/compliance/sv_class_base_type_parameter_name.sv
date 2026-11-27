// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.13, 8.25: a derived class names the type parameter of
// its parameterized base, which the extends clause binds to the derived
// class's own type parameter: inside D #(byte) the base's T is byte, inside
// D #(shortint) it is shortint, and a second level of derivation keeps it.
module top;
  class B #(type T = int);
    T held;
  endclass

  class D #(type U = int) extends B #(U);
    function int width();
      T probe;
      return $bits(probe);
    endfunction
    function T pass(T value);
      held = value;
      return held;
    endfunction
  endclass

  class E extends D #(logic [11:0]);
    function int width_e();
      T probe;
      return $bits(probe);
    endfunction
  endclass

  int failures;

  initial begin
    static D #(byte) a = new;
    static D #(shortint) b = new;
    static D c = new;
    static E e = new;
    if (a.width() != 8 || b.width() != 16 || c.width() != 32) failures++;
    if (e.width() != 12 || e.width_e() != 12) failures++;
    if (a.pass(8'sh7f) != 127 || b.pass(-2) != -2) failures++;
    if (e.pass(12'hfff) != 12'hfff) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
