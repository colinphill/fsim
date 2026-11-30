// fsim: top=sv_uvm_analysis_imp_write_resolution
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800.2-2020 12.2.10.2.2: the write of uvm_analysis_imp #(T, IMP) calls
// `m_imp.write(t)` with m_imp of type IMP, so an analysis port's write
// (12.2.10.1) runs the write that member selection resolves to in IMP's
// class (IEEE 1800-2023 8.25). A non-virtual write overridden in a class
// derived from IMP's is not called through it; a virtual one dispatches on
// the object's class (8.20). Expected values from the LRM and Vivado xsim
// 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

class sv_uair_sb extends uvm_component;
  int total;
  int derived_calls;
  uvm_analysis_imp #(int, sv_uair_sb) imp;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
  endfunction
  function void write(int t);
    total += t;
  endfunction
endclass

class sv_uair_sb2 extends sv_uair_sb;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void write(int t);
    derived_calls++;
  endfunction
endclass

class sv_uair_vb extends uvm_component;
  int base_total;
  int derived_total;
  uvm_analysis_imp #(int, sv_uair_vb) imp;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
  endfunction
  virtual function void write(int t);
    base_total += t;
  endfunction
endclass

class sv_uair_vb2 extends sv_uair_vb;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  virtual function void write(int t);
    derived_total += t;
  endfunction
endclass

class sv_uair_env extends uvm_component;
  `uvm_component_utils(sv_uair_env)
  uvm_analysis_port #(int) ap;
  sv_uair_sb2 s;
  sv_uair_vb2 v;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    ap = new("ap", this);
    s = new("s", this);
    v = new("v", this);
  endfunction
  function void connect_phase(uvm_phase phase);
    ap.connect(s.imp);
    ap.connect(v.imp);
  endfunction
  task run_phase(uvm_phase phase);
    phase.raise_objection(this);
    ap.write(3);
    ap.write(4);
    if (s.total == 7 && s.derived_calls == 0 && v.base_total == 0
        && v.derived_total == 7)
      $display("PASS");
    else
      $display("FAIL total=%0d derived_calls=%0d base_total=%0d derived_total=%0d",
        s.total, s.derived_calls, v.base_total, v.derived_total);
    phase.drop_objection(this);
  endtask
endclass

module sv_uvm_analysis_imp_write_resolution;
  initial run_test("sv_uair_env");
endmodule
