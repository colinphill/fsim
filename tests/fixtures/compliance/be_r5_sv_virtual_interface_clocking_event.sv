// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 14.3, 14.13 and 25.9: `@(h.cb)` waits for the clocking
// event of block cb in the interface instance the virtual interface handle
// designates when the wait begins. The handle is a variable (`vif`), an
// element of an array of handles (`vifs[1]`), a modport handle (`vmp`), a
// class property read in a method (`vif`) or through an object (`dv.vif`),
// or a variable of another instance named hierarchically (`t.vif`, 23.6).
// A member through an object's handle (`dv.vif.clk`) is waited on the same
// way. The handles designate b1, whose clock is offset from b0's, so each
// wait ends on b1's edges (gate BE R5: the block's event found by the
// name's record, never by joining or splitting the name's text).
// (Vivado xsim 2025.2.1 disagrees: it waits on the first instance's clock,
// b0's, for every form but the class method, "FAIL '{15,35,55,75,87,105,
// 125}"; with both clocks equal it agrees. Recorded as X-BE-R5-VICB.)
interface bus_if(input logic clk);
  logic [3:0] d;
  clocking cb @(posedge clk);
    input d;
  endclocking
  modport mp(clocking cb);
endinterface
module holder;
  virtual bus_if vif;
endmodule
class drv;
  virtual bus_if vif;
  task wait_twice();
    repeat (2) @(vif.cb);
  endtask
endclass
module top;
  logic clk0 = 0;
  logic clk1 = 0;
  always #5 clk0 = ~clk0;
  initial #2 forever #5 clk1 = ~clk1;
  bus_if b0(clk0);
  bus_if b1(clk1);
  holder t();
  virtual bus_if vif;
  virtual bus_if vifs[2];
  virtual bus_if.mp vmp;
  drv dv;
  time ends[$];
  initial begin
    vif = b1;
    t.vif = b1;
    vifs[0] = b0;
    vifs[1] = b1;
    vmp = b1;
    dv = new;
    dv.vif = b1;
    repeat (2) @(vif.cb);
    ends.push_back($time);
    repeat (2) @(t.vif.cb);
    ends.push_back($time);
    repeat (2) @(vifs[1].cb);
    ends.push_back($time);
    repeat (2) @(vmp.cb);
    ends.push_back($time);
    dv.wait_twice();
    ends.push_back($time);
    repeat (2) @(dv.vif.cb);
    ends.push_back($time);
    repeat (2) @(posedge dv.vif.clk);
    ends.push_back($time);
    // b1's rising edges are at 7, 17, 27, ...: each form waits two.
    if (ends.size() == 7 && ends[0] == 17 && ends[1] == 37 && ends[2] == 57
        && ends[3] == 77 && ends[4] == 97 && ends[5] == 117
        && ends[6] == 137)
      $display("PASS");
    else
      $display("FAIL %p", ends);
    $finish;
  end
endmodule
