// fsim-expect-run: top=be_r5_sv_virtual_interface_null_method_call std=2017
// fsim-expect-text: virtual interface method called through a null handle
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 25.9: "attempting to use a null virtual interface shall
// result in a fatal run-time error". A task called through a virtual
// interface handle that designates no instance stops the simulation; it is
// never skipped (gate BE R5; fsim skipped the call before). Vivado xsim
// 2025.2.1 agrees ("Accessing null or invalid reference to virtual
// interface is not allowed").
interface bus_if;
  int n;
  task t(int a); n += a; endtask
endinterface
module be_r5_sv_virtual_interface_null_method_call;
  bus_if b0();
  virtual bus_if vif;
  initial begin
    #1 vif.t(1);
    $display("FAIL: the call returned, n=%0d", b0.n);
  end
endmodule
