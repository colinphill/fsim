// fsim: top=be_sv_virtual_interface_nested_instance_call
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.3, 25.9: v1.sub.f() calls the function of the interface
// instance `sub` inside the instance the virtual interface designates: it
// runs in that nested instance (its parameter N = 5, its own v, and the
// name c.w of the instance nested in it, 23.6), not in the outer one.
// o1.sub: v = 11, c.w = 30000 -> 30511; o2.sub: v = 22, c.w = 40000 ->
// 40522; the task form likewise. Each instance is designated by its own
// handle. Vivado xsim 2025.2.1 disagrees (X-BE-02): it runs every v*.sub
// call on o1.sub.
interface cellif;
  int w;
endinterface

interface leaf #(parameter int N = 1);
  int v;
  cellif c();
  function int f();
    return N * 100 + v + c.w;
  endfunction
  task t(output int r);
    r = N * 1000 + v + c.w;
  endtask
endinterface

interface outer;
  int v;
  leaf #(.N(5)) sub();
endinterface

module be_sv_virtual_interface_nested_instance_call;
  outer o1();
  outer o2();
  virtual outer v1, v2;
  int r1, r2, t1, t2;
  initial begin
    o1.v = 99;
    o2.v = 98;
    o1.sub.v = 11;
    o2.sub.v = 22;
    o1.sub.c.w = 30000;
    o2.sub.c.w = 40000;
    v1 = o1;
    v2 = o2;
    r1 = v1.sub.f();
    v1.sub.t(t1);
    r2 = v2.sub.f();
    v2.sub.t(t2);
    if (r1 == 30511 && r2 == 40522 && t1 == 35011 && t2 == 45022) $display("PASS");
    else $display("FAIL r1=%0d r2=%0d t1=%0d t2=%0d", r1, r2, t1, t2);
    $finish;
  end
endmodule
