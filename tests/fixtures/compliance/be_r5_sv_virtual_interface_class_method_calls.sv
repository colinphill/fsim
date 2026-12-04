// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9, 8.4, 8.11: tasks and functions called through a
// virtual interface handle held by a class property, in a method (`vif.t()`,
// `this.vif.t()`, `this.vif.sub.f()`) and through an object (`dv.vif.t()`,
// `dv.vif.sub.f()`), run on the instance the handle designates (b1) and on
// its nested instance. Elaboration finds the handle, the object and the
// nested instance from the call's record (gate BE R5; the `this.` and
// object forms were rejected before, FSIM-ELAB-HIR-001). (Vivado xsim
// 2025.2.1 runs the nested calls on b0.sub and returns wrong values:
// "RES 31 100 7 1032 '{4,3,6,13} ..."; recorded as X-BE-R5-VICALL.)
interface sub_if;
  int n;
  function int f(int a); return a + n; endfunction
  task t(int a); n += a; endtask
endinterface
interface bus_if;
  int n;
  sub_if sub();
  function int f(int a); return a * 2 + n; endfunction
  task t(int a); n += a; endtask
endinterface
class drv;
  virtual bus_if vif;
  int r[4];
  task run();
    vif.t(1);
    vif.sub.t(2);
    r[0] = vif.f(1);
    r[1] = vif.sub.f(1);
    this.vif.t(4);
    r[2] = this.vif.f(2);
    this.vif.sub.t(8);
    r[3] = this.vif.sub.f(3);
  endtask
endclass
module top;
  // Typed patterns: an untyped one has no type outside an assignment-like
  // context (10.8, 10.9).
  typedef int r4_t[4];
  typedef int q2_t[2];
  bus_if b0();
  bus_if b1();
  drv dv;
  int q[2];
  initial begin
    b0.n = 100; b1.n = 10; b0.sub.n = 1000; b1.sub.n = 7;
    dv = new;
    dv.vif = b1;
    dv.run();
    dv.vif.t(16);
    q[0] = dv.vif.f(1);
    dv.vif.sub.t(32);
    q[1] = dv.vif.sub.f(1);
    if (b1.n == 31 && b0.n == 100 && b1.sub.n == 49 && b0.sub.n == 1000
        && dv.r == r4_t'{13, 10, 19, 20} && q == q2_t'{33, 50})
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %p %p", b1.n, b0.n, b1.sub.n, b0.sub.n,
               dv.r, q);
  end
endmodule
