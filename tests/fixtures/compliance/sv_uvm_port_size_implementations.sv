// fsim: top=sv_uvm_port_size_implementations
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800.2-2020 5.5.2.12, 5.5.2.14, F.2.3: size() is the number of
// implementation ports a port reaches through its connections, resolved
// when end_of_elaboration starts: a port connected to a port connected to an
// imp, and a port connected to an export connected to an imp, each reach one
// imp; an imp is its own; an unconnected analysis port reaches none, and a
// port reaching the same imp twice counts it once. Writes reach each imp.
// Expected values from the LRM and Vivado xsim 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

class sv_upsi_sb extends uvm_component;
  uvm_analysis_imp #(int, sv_upsi_sb) imp;
  int total;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
  endfunction
  function void write(int t);
    total += t;
  endfunction
endclass

class sv_upsi_env extends uvm_component;
  uvm_analysis_port #(int) p1, p2, p3, both, lone;
  uvm_analysis_export #(int) e1;
  sv_upsi_sb s1, s2;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    p1 = new("p1", this);
    p2 = new("p2", this);
    p3 = new("p3", this);
    both = new("both", this);
    lone = new("lone", this);
    e1 = new("e1", this);
    s1 = new("s1", this);
    s2 = new("s2", this);
  endfunction
  function void connect_phase(uvm_phase phase);
    p1.connect(p2);
    p2.connect(s1.imp);
    p3.connect(e1);
    e1.connect(s2.imp);
    both.connect(p2);
    both.connect(s1.imp);
    both.connect(e1);
  endfunction
  task run_phase(uvm_phase phase);
    phase.raise_objection(this);
    p1.write(3);
    p3.write(5);
    both.write(10);
    lone.write(7);
    if (p1.size() == 1 && p2.size() == 1 && p3.size() == 1
        && e1.size() == 1 && s1.imp.size() == 1 && both.size() == 2
        && lone.size() == 0 && s1.total == 13 && s2.total == 15)
      $display("PASS");
    else
      $display("FAIL p1=%0d p2=%0d p3=%0d e1=%0d imp=%0d both=%0d lone=%0d s1=%0d s2=%0d",
        p1.size(), p2.size(), p3.size(), e1.size(), s1.imp.size(),
        both.size(), lone.size(), s1.total, s2.total);
    phase.drop_objection(this);
  endtask
endclass

class sv_upsi_test extends uvm_test;
  `uvm_component_utils(sv_upsi_test)
  sv_upsi_env env;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    env = new("env", this);
  endfunction
endclass

module sv_uvm_port_size_implementations;
  initial run_test("sv_upsi_test");
endmodule
