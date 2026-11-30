// fsim: top=sv_uvm_analysis_imp_decl_write
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800.2-2020 B.5.1 (`uvm_analysis_imp_decl(SFX)`) declares a class
// uvm_analysis_imp<SFX> whose write calls `m_imp.write<SFX>(t)`, so an
// analysis port connected to such an imp delivers each write to the
// implementing component's write<SFX>, beside the writes a plain
// uvm_analysis_imp of the same component delivers to its write (12.2.10.1,
// 12.2.10.2.2). Expected values from the LRM and Vivado xsim 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

`uvm_analysis_imp_decl(_sv_uaid_b)

class sv_uaid_sb extends uvm_component;
  int total;
  int btotal;
  int bcalls;
  uvm_analysis_imp #(int, sv_uaid_sb) imp;
  uvm_analysis_imp_sv_uaid_b #(int, sv_uaid_sb) impb;
  function new(string name, uvm_component parent);
    super.new(name, parent);
    imp = new("imp", this);
    impb = new("impb", this);
  endfunction
  function void write(int t);
    total += t;
  endfunction
  function void write_sv_uaid_b(int t);
    btotal += t;
    bcalls++;
  endfunction
endclass

class sv_uaid_env extends uvm_component;
  `uvm_component_utils(sv_uaid_env)
  uvm_analysis_port #(int) ap;
  uvm_analysis_port #(int) bp;
  sv_uaid_sb s;
  function new(string name, uvm_component parent);
    super.new(name, parent);
  endfunction
  function void build_phase(uvm_phase phase);
    ap = new("ap", this);
    bp = new("bp", this);
    s = new("s", this);
  endfunction
  function void connect_phase(uvm_phase phase);
    ap.connect(s.imp);
    bp.connect(s.impb);
  endfunction
  task run_phase(uvm_phase phase);
    phase.raise_objection(this);
    ap.write(3);
    bp.write(10);
    bp.write(5);
    ap.write(4);
    if (s.total == 7 && s.btotal == 15 && s.bcalls == 2)
      $display("PASS");
    else
      $display("FAIL total=%0d btotal=%0d bcalls=%0d", s.total, s.btotal,
        s.bcalls);
    phase.drop_objection(this);
  endtask
endclass

module sv_uvm_analysis_imp_decl_write;
  initial run_test("sv_uaid_env");
endmodule
