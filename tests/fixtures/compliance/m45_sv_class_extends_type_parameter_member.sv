// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.13: a class whose base is its type parameter
// (`class C #(type T = B) extends T`) inherits the members of the class each
// specialization binds T to: through a handle, in its own body (bare and
// through `this`), static methods, and task calls written as statements.
// Vivado xsim 2025.2.1 prints PASS.
class B;
  int b = 1;
  int log;
  function int get(); return 101; endfunction
  task t(int x); log = x + 1; endtask
  static function int s(); return 7; endfunction
endclass
class D;
  int b = 2;
  int log;
  function int get(); return 205; endfunction
  task t(int x); log = x + 2; endtask
  static function int s(); return 9; endfunction
endclass
class C #(type T = B) extends T;
  function int getb(); return b; endfunction
  function int getthisb(); return this.b; endfunction
  function int callget(); return get(); endfunction
  task callt(int x); t(x); endtask
endclass
module top;
  C #(D) c;
  C e;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    c = new;
    e = new;
    check("c.b", c.b, 2);
    check("c.get()", c.get(), 205);
    check("e.b", e.b, 1);
    check("e.get()", e.get(), 101);
    check("c.getb()", c.getb(), 2);
    check("c.getthisb()", c.getthisb(), 2);
    check("c.callget()", c.callget(), 205);
    check("e.getb()", e.getb(), 1);
    check("e.callget()", e.callget(), 101);
    check("c.s()", c.s(), 9);
    check("e.s()", e.s(), 7);
    c.t(10);
    check("c.t", c.log, 12);
    e.t(10);
    check("e.t", e.log, 11);
    c.callt(20);
    check("c.callt", c.log, 22);
    e.callt(20);
    check("e.callt", e.log, 21);
    if (errors == 0) $display("PASS");
  end
endmodule
