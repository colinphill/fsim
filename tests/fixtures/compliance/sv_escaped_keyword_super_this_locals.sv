// fsim: top=sv_escaped_keyword_super_this_locals
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 5.6.1, 5.6.2: a keyword preceded by a backslash is an
// escaped identifier, not the keyword, so locals `\super` and `\this` leave
// the keywords `super` and `this` (8.15, 8.11) denoting the base class and
// the object: `super.get()`, `super.set()` and `this.v` still reach them,
// while `\super` and `\this` name the locals. Expected values from the LRM
// and Vivado xsim 2025.2.1.
class sv_ekst_base;
  int v = 1;
  function int get();
    return v;
  endfunction
  function void set(int value);
    v = value;
  endfunction
endclass

class sv_ekst_derived extends sv_ekst_base;
  int v = 2;
  function int f();
    automatic int \super = 40;
    automatic int \this = 7;
    return super.get() + this.v;
  endfunction
  function int g();
    automatic int \super = 40;
    automatic int \this = 7;
    super.set(5);
    return \super + \this + super.get();
  endfunction
endclass

module sv_escaped_keyword_super_this_locals;
  initial begin
    static sv_ekst_derived c = new;
    static int f = c.f();
    static int g = c.g();
    if (f == 3 && g == 52 && c.v == 2)
      $display("PASS");
    else
      $display("FAIL f=%0d g=%0d v=%0d", f, g, c.v);
  end
endmodule
