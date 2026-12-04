// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9, 25.3: a task or function called through a virtual
// interface handle (`vif.t()`, `vif.f()`) runs on the interface instance
// the handle designates, and one called on a nested instance through it
// (`vif.sub.t()`, `vif.sub.f()`) on that instance's nested instance. The
// handle designates b1; b0 and its nested instance are untouched. Elaboration
// finds the handle and the nested instance from the call's record, never by
// splitting the receiver's text (gate BE R5). (Vivado xsim 2025.2.1 runs
// `vif.sub.t(3)` on b0.sub: "FAIL 15 100 '{17,0,0,0} 7 1003"; recorded as
// X-BE-R5-VICALL.)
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
module top;
  bus_if b0();
  bus_if b1();
  virtual bus_if vif;
  int r[4];
  initial begin
    b0.n = 100; b1.n = 10; b0.sub.n = 1000; b1.sub.n = 7;
    vif = b1;
    vif.t(5);
    r[0] = vif.f(1);
    vif.sub.t(3);
    r[1] = vif.sub.f(2);
    void'(vif.f(4));
    void'(vif.sub.f(4));
    if (b1.n == 15 && b0.n == 100 && r[0] == 17 && b1.sub.n == 10
        && b0.sub.n == 1000 && r[1] == 12)
      $display("PASS");
    else
      $display("FAIL %0d %0d %p %0d %0d", b1.n, b0.n, r, b1.sub.n, b0.sub.n);
  end
endmodule
