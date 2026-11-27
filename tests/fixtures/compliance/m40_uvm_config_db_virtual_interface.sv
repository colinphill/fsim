// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// A virtual interface stored with uvm_config_db and uvm_resource_db and read
// back by components (IEEE 1800.2-2020 C.4.2 uvm_config_db set/get, C.2.4
// uvm_resource_db set/read_by_name; IEEE 1800-2023 25.9 virtual
// interfaces): the handle read denotes the interface instance, so writes
// through it reach the instance's variables and its clock is observed.
import uvm_pkg::*;
`include "uvm_macros.svh"

interface bus_if (input logic clk);
  logic [7:0] data;
endinterface

class driver extends uvm_component;
  `uvm_component_utils(driver)
  virtual bus_if vif;
  virtual bus_if rvif;
  bit got_config;
  bit got_resource;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    super.build_phase(phase);
    got_config = uvm_config_db#(virtual bus_if)::get(this, "", "vif", vif);
  endfunction
  function void connect_phase(uvm_phase phase);
    super.connect_phase(phase);
    got_resource = uvm_resource_db#(virtual bus_if)::read_by_name(
      "shared", "bus", rvif);
  endfunction
  task run_phase(uvm_phase phase);
    phase.raise_objection(this);
    if (!got_config || vif == null) begin
      $display("FAIL config_db get of the virtual interface");
    end else if (!got_resource || rvif == null) begin
      $display("FAIL resource_db read_by_name of the virtual interface");
    end else begin
      vif.data <= 8'h5a;
      repeat (2) @(posedge vif.clk);
      if (rvif.data === 8'h5a && top.bus.data === 8'h5a) begin
        $display("PASS");
      end else begin
        $display("FAIL data %h %h", rvif.data, top.bus.data);
      end
    end
    phase.drop_objection(this);
  endtask
endclass

class test extends uvm_test;
  `uvm_component_utils(test)
  driver drv;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    super.build_phase(phase);
    drv = driver::type_id::create("drv", this);
  endfunction
endclass

module top;
  logic clk = 0;
  bus_if bus (clk);
  always #5 clk = !clk;
  initial begin
    uvm_config_db#(virtual bus_if)::set(null, "uvm_test_top.drv", "vif", bus);
    uvm_resource_db#(virtual bus_if)::set("shared", "bus", bus);
    run_test("test");
  end
endmodule
