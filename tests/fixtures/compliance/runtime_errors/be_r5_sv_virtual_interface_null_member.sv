// fsim-expect-run: top=be_r5_sv_virtual_interface_null_member std=2017
// fsim-expect-text: virtual interface member accessed through a null handle
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9: "A virtual interface shall be initialized before
// referencing a component of the virtual interface; it has the value null
// before it is initialized. Attempting to use a null virtual interface shall
// result in a fatal run-time error." vif is never assigned, so reading
// vif.d is that error (gate BE R5; fsim read X before).
// (Vivado xsim 2025.2.1 also stops: "Accessing null or invalid reference to
// virtual interface is not allowed.")
interface be_r5_null_bus(input logic clk);
  logic [3:0] d = 4'h5;
endinterface
module be_r5_sv_virtual_interface_null_member;
  logic clk = 0;
  be_r5_null_bus b0(clk);
  virtual be_r5_null_bus vif;
  logic [3:0] x;
  initial begin
    x = vif.d;
    $display("read %b", x);
  end
endmodule
