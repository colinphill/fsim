// fsim: top=sv_uvm_port_connection_count_errors
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800.2-2020 5.5.2.1, 5.5.2.15, F.2.2.2, F.7.3.2: just before
// end_of_elaboration, each port, export and imp resolves its connections, its
// providers first, in the order of the component tree (children by name, each
// child's subtree before it); one whose count of implementations is below its
// minimum, or above a bounded maximum, reports a UVM_ERROR "Connection Error"
// from its port component, whose name is the port's full name. An error by
// then stops the run with the UVM_FATAL BUILDERR (the library's
// uvm_root::phase_started); its UVM_EXIT action calls die: no
// end_of_elaboration_phase or run_phase runs, the report summary prints,
// then $finish. Expected values from the LRM, the library and Vivado xsim
// 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

class sv_upcce_flags;
  static bit eoe_ran;
  static bit run_ran;
endclass

class sv_upcce_port extends uvm_port_base #(uvm_tlm_if_base #(int, int));
  function new(string name, uvm_component parent, int min_size,
               int max_size);
    super.new(name, parent, UVM_PORT, min_size, max_size);
  endfunction
  virtual function string get_type_name();
    return "sv_upcce_port";
  endfunction
endclass

class sv_upcce_sink extends uvm_component;
  uvm_analysis_imp #(int, sv_upcce_sink) imp;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
  endfunction
  function void write(int t);
  endfunction
endclass

class sv_upcce_env extends uvm_component;
  uvm_analysis_port #(int) lone;
  uvm_analysis_export #(int) dangling;
  uvm_analysis_export #(int) a_ok, b_ok;
  sv_upcce_port wide, narrow;
  sv_upcce_sink s1, s2;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    lone = new("lone", this);
    dangling = new("dangling", this);
    a_ok = new("a_ok", this);
    b_ok = new("b_ok", this);
    wide = new("wide", this, 0, 1);
    narrow = new("narrow", this, 2, 3);
    s1 = new("s1", this);
    s2 = new("s2", this);
  endfunction
  function void connect_phase(uvm_phase phase);
    lone.connect(dangling);
    a_ok.connect(s1.imp);
    b_ok.connect(s2.imp);
    wide.connect(a_ok);
    wide.connect(b_ok);
    narrow.connect(a_ok);
  endfunction
endclass

class sv_upcce_test extends uvm_test;
  `uvm_component_utils(sv_upcce_test)
  sv_upcce_env e;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    e = new("e", this);
  endfunction
  function void end_of_elaboration_phase(uvm_phase phase);
    sv_upcce_flags::eoe_ran = 1;
  endfunction
  task run_phase(uvm_phase phase);
    sv_upcce_flags::run_ran = 1;
  endtask
endclass

module sv_uvm_port_connection_count_errors;
  initial run_test("sv_upcce_test");
  final begin
    if (!sv_upcce_flags::eoe_ran && !sv_upcce_flags::run_ran)
      $display("PASS");
    else
      $display("FAIL eoe_ran=%0d run_ran=%0d", sv_upcce_flags::eoe_ran,
        sv_upcce_flags::run_ran);
  end
endmodule
