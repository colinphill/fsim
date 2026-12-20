// fsim-expect-run: top=be_r5_sv_virtual_interface_null_clocking_wait std=2017
// fsim-expect-text: virtual interface member accessed through a null handle
// fsim-expect-run: top=be_r5_sv_virtual_interface_null_member std=2017
// fsim-expect-text: virtual interface member accessed through a null handle
// fsim-expect-run: top=be_r5_sv_virtual_interface_null_method_call std=2017
// fsim-expect-text: virtual interface method called through a null handle
// fsim-expect-run: top=sv_stream_unpack_partial_element std=2017
// fsim-expect-text: a bit stream does not fill a whole number of elements of its variable-size target
// fsim-expect-run: top=sv_typeless_mailbox_get_mismatch std=2017
// fsim-expect-text: mailbox message type is not equivalent to the type of the message variable
// SPDX-License-Identifier: Apache-2.0
// Topic file: 5 run-time error designs, each run as its own case (run_runtime_error.cmake).

// ==== be_r5_sv_virtual_interface_null_clocking_wait ====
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

// ==== be_r5_sv_virtual_interface_null_member ====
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

// ==== be_r5_sv_virtual_interface_null_method_call ====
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

// ==== sv_stream_unpack_partial_element ====
// IEEE 1800-2023 11.4.14.4, 6.24.3: a variable-size target of a streaming
// unpack is resized as in a cast to take the bits left; when those are not
// a whole number of its elements the sizes differ, an error. Here the
// source is a queue, so the size is known only at run time: 24 bits into
// 5-bit elements.
module sv_stream_unpack_partial_element;
  byte source[$];
  bit [4:0] n[$];

  initial begin
    source = '{8'h12, 8'h34, 8'h56};
    {>>{n}} = {>>{source}};
    $display("PASS");
    $finish;
  end
endmodule

// ==== sv_typeless_mailbox_get_mismatch ====
// IEEE 1800-2023 15.4.5: a get from a typeless mailbox whose oldest message
// has a type not equivalent to the type of the get's variable is a
// run-time error. Here the message is an int and the variable a string.
module sv_typeless_mailbox_get_mismatch;
  mailbox box = new;
  initial begin
    string s;
    box.put(1);
    box.get(s);
    $display("reached");
  end
endmodule
