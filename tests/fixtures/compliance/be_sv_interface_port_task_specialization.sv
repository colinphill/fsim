// fsim: top=be_sv_interface_port_task_specialization
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.3, 25.7: a task called through an interface port runs in
// the interface instance connected to it, with that instance's parameters:
// ifc is pif #(.W(16)), so the formal d of tsk is 16 bits wide even though
// the module that calls it sees only the port, and W defaults to 8.
// seen == $bits(d) * 1000 + W == 16016. (Vivado xsim 2025.2.1 prints PASS.)
interface pif #(parameter int W = 8);
  int seen;
  task tsk(input logic [W-1:0] d);
    seen = $bits(d) * 1000 + W;
  endtask
endinterface

module user(pif ifc);
  initial begin
    #1 ifc.tsk('0);
  end
endmodule

module be_sv_interface_port_task_specialization;
  pif #(.W(16)) ifc();
  user uut(.ifc);
  initial begin
    #2;
    if (ifc.seen == 16016) $display("PASS");
    else $display("FAIL seen=%0d", ifc.seen);
    $finish;
  end
endmodule
