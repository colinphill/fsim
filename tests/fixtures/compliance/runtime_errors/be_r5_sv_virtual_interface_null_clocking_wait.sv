// fsim-expect-run: top=be_r5_sv_virtual_interface_null_clocking_wait std=2017
// fsim-expect-text: virtual interface member accessed through a null handle
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9 and 14.13: waiting for a clocking block's event
// through a virtual interface (`@(vif.cb)`) uses the handle when the wait
// begins; vif is still null at time 0, and "attempting to use a null
// virtual interface shall result in a fatal run-time error" (gate BE R5;
// fsim fell through the wait at time 0 before).
// (Vivado xsim 2025.2.1 disagrees: it waits until the handle is assigned
// and wakes at 5; recorded as X-BE-R5-VINULL.)
interface be_r5_null_cb_bus(input logic clk);
  logic [3:0] d;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface
module be_r5_sv_virtual_interface_null_clocking_wait;
  logic clk = 0;
  always #5 clk = ~clk;
  be_r5_null_cb_bus b0(clk);
  virtual be_r5_null_cb_bus vif;
  initial begin
    @(vif.cb);
    $display("woke at %0t", $time);
    $finish;
  end
  initial #3 vif = b0;
endmodule
