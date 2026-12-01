// fsim: top=be_sv_interface_port_task_shadowed_static
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 13.3.2, 23.9, 25.3: a static task of an interface keeps its
// static variables in the interface instance; a call through an interface
// port runs in the instance connected to it. Inside tsk the local `count`
// hides the interface's `count` (lexical scope first, 23.9), so a call
// increments ifc_N.tsk.count and leaves ifc_N.count alone; each port reaches
// only its own connected instance. u0 calls through its port twice, u1 three
// times: a.tsk.count == 2, b.tsk.count == 3, a.count == 100, b.count == 200,
// and each call returns its instance's tsk.count + count * 1000.
// (Vivado xsim 2025.2.1 prints PASS.)
interface shadow_if;
  int count;
  task tsk(output int r);
    static int count = 0;
    count = count + 1;
    r = count + shadow_if.count * 1000;
  endtask
endinterface

module shadow_user #(parameter int N = 1) (shadow_if p);
  int last;
  initial begin
    #1;
    repeat (N) p.tsk(last);
  end
endmodule

module be_sv_interface_port_task_shadowed_static;
  shadow_if a();
  shadow_if b();
  shadow_user #(.N(2)) u0(.p(a));
  shadow_user #(.N(3)) u1(.p(b));
  int failures;
  initial begin
    a.count = 100;
    b.count = 200;
    #2;
    if (a.tsk.count !== 2) failures++;
    if (b.tsk.count !== 3) failures++;
    if (a.count !== 100 || b.count !== 200) failures++;
    if (u0.last !== 100002 || u1.last !== 200003) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d: %0d %0d %0d %0d %0d %0d", failures, a.tsk.count,
                  b.tsk.count, a.count, b.count, u0.last, u1.last);
  end
endmodule
