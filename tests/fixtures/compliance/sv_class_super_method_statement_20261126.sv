// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.15, 8.20, 13.4.1: `super.f(x);` called as a statement in
// an override runs the base class's method itself, never the override of
// the object's class (no recursion), whether the base method is virtual and
// the override is declared virtual or not; a void function and a task both.
// The value form `return super.g(x) * 2;` is the guard. Expected values
// from the LRM and Vivado xsim 2025.2.1.
module top;
  class P;
    int k;
    int trail;
    virtual function void f(int x);
      k = x;
      trail = trail * 10 + 1;
    endfunction
    virtual function void h(int x);
      k = k + x;
    endfunction
    virtual task t(int x);
      k = k * x;
    endtask
    virtual function int g(int x);
      return x + 1;
    endfunction
  endclass
  class E extends P;
    virtual function void f(int x);
      super.f(x + 1);
      trail = trail * 10 + 2;
    endfunction
    // Not declared virtual: still an override of the virtual P::h (8.20).
    function void h(int x);
      super.h(x * 3);
    endfunction
    virtual task t(int x);
      super.t(x + 1);
    endtask
    virtual function int g(int x);
      return super.g(x) * 2;
    endfunction
  endclass
  class F extends E;
    virtual function void f(int x);
      super.f(x * 2);
      trail = trail * 10 + 3;
    endfunction
  endclass

  initial begin
    E e;
    P p;
    F q;
    static int failures = 0;
    e = new;
    p = e;
    p.f(9);
    if (e.k != 10 || e.trail != 12) begin
      $display("FAIL statement form k=%0d trail=%0d", e.k, e.trail);
      failures++;
    end
    p.h(2);
    if (e.k != 16) begin
      $display("FAIL non-virtual override k=%0d", e.k);
      failures++;
    end
    p.t(3);
    if (e.k != 64) begin
      $display("FAIL task form k=%0d", e.k);
      failures++;
    end
    if (p.g(4) != 10 || e.g(1) != 4) begin
      $display("FAIL value form %0d %0d", p.g(4), e.g(1));
      failures++;
    end
    q = new;
    p = q;
    p.f(5);
    if (q.k != 11 || q.trail != 123) begin
      $display("FAIL chain k=%0d trail=%0d", q.k, q.trail);
      failures++;
    end
    if (failures == 0) $display("PASS");
  end
endmodule
