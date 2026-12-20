// fsim: top=m45_sv_class_scope_through_typedef_base top=top top=sv_uvm_analysis_imp_decl_write top=sv_uvm_analysis_imp_write_resolution top=sv_uvm_object_copy_user_do_copy
// SPDX-License-Identifier: Apache-2.0
// Topic file: 5 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== m45_sv_class_scope_through_typedef_base ====
// IEEE 1800-2023 6.18, 8.13, 8.23 and 8.25.1: a typedef selected through a
// class scope names the type the selected specialization declares. Through
// a typedef of a specialization (`typedef C #(8) c8_t; c8_t::t`) it is the
// typedef of C #(8); through a class that inherits it (`D::t`, D extends
// B #(8)) it is the typedef of the base specialization the extends clause
// selects, also when that clause names the derived class's own parameter
// (`E #(6)::t`, E #(N) extends B #(N)), and through an imported package
// typedef whose actual is a package parameter, also named with its
// package (`pkg::cp_t::t`). Static methods selected the same
// ways run in those specializations. Expected values from the LRM and
// Vivado xsim 2025.2.1.
class B #(int W = 4);
  typedef logic [W-1:0] t;
  static function t ones();
    return '1;
  endfunction
endclass

class D extends B #(8);
endclass

class E #(int N = 1) extends B #(N);
endclass

class C #(int W = 2);
  typedef logic [W-1:0] t;
  static function int width();
    return W;
  endfunction
endclass

typedef C #(8) c8_t;

// A package typedef of a specialization whose actual is a package
// parameter, imported: the actual means the package's parameter (26.3).
package m45_cstb_pkg;
  parameter int PW = 5;
  class PC #(int W = 2);
    typedef logic [W-1:0] t;
    static function int width();
      return W;
    endfunction
  endclass
  typedef PC #(PW) cp_t;
endpackage
import m45_cstb_pkg::*;

module m45_sv_class_scope_through_typedef_base;
  D::t x;
  c8_t::t y;
  E #(6)::t z;
  cp_t::t p;
  m45_cstb_pkg::cp_t::t q;
  initial begin
    x = D::ones();
    z = E #(6)::ones();
    if ($bits(x) == 8 && $bits(y) == 8 && $bits(z) == 6 && x == 8'hff
        && z == 6'h3f && c8_t::width() == 8 && $bits(p) == 5
        && $bits(q) == 5 && cp_t::width() == 5)
      $display("PASS");
    else
      $display("FAIL bits=%0d/%0d/%0d/%0d/%0d x=%h z=%h w=%0d/%0d", $bits(x),
               $bits(y), $bits(z), $bits(p), $bits(q), x, z, c8_t::width(),
               cp_t::width());
  end
endmodule
`resetall

// ==== m45_sv_package_assoc_foreach_index_types ====
// IEEE 1800-2023 12.7.3, 7.8.2-7.8.4, 26.3: a foreach over an associative
// array iterates its indices in index order with a loop variable of the index
// type, here for collections of a package (named through a wildcard import)
// and of a package class: int, byte, bit [3:0], shortint, a typedef of a
// packed vector and an enumeration (F-K-SV44: the bounded form was taken,
// FSIM-ELAB-SVQUERY-003). Values verified on Vivado xsim 2025.2.1.
package assoc_pkg;
  typedef enum {RED, GREEN, BLUE} color_t;
  typedef bit [7:0] byte_key_t;
  class store;
    int by_int[int];
    int by_byte[byte];
    int by_bits[bit [3:0]];
    int by_enum[color_t];
    int by_td[byte_key_t];
    int by_signed[shortint];
  endclass
  int pkg_by_int[int];
endpackage
import assoc_pkg::*;
module top;
  string seen;
  initial begin
    static store st = new;
    color_t c;
    st.by_int[-3] = 1; st.by_int[7] = 2;
    st.by_byte[-1] = 3; st.by_byte[5] = 4;
    st.by_bits[4'hf] = 5; st.by_bits[4'h2] = 6;
    st.by_enum[BLUE] = 7; st.by_enum[RED] = 8;
    st.by_td[8'hff] = 9; st.by_td[8'h01] = 10;
    st.by_signed[-300] = 11; st.by_signed[2] = 12;
    pkg_by_int[9] = 13; pkg_by_int[-9] = 14;
    foreach (st.by_int[k]) seen = {seen, $sformatf("I%0d=%0d ", k, st.by_int[k])};
    foreach (st.by_byte[k]) seen = {seen, $sformatf("B%0d=%0d ", k, st.by_byte[k])};
    foreach (st.by_bits[k]) seen = {seen, $sformatf("T%0d=%0d ", k, st.by_bits[k])};
    foreach (st.by_enum[k]) begin c = k; seen = {seen, $sformatf("E%s=%0d ", c.name(), st.by_enum[k])}; end
    foreach (st.by_td[k]) seen = {seen, $sformatf("D%0d=%0d ", k, st.by_td[k])};
    foreach (st.by_signed[k]) seen = {seen, $sformatf("S%0d=%0d ", k, st.by_signed[k])};
    foreach (pkg_by_int[k]) seen = {seen, $sformatf("P%0d=%0d ", k, pkg_by_int[k])};
    if (seen == "I-3=1 I7=2 B-1=3 B5=4 T2=6 T15=5 ERED=8 EBLUE=7 D1=10 D255=9 S-300=11 S2=12 P-9=14 P9=13 ")
      $display("PASS");
    else
      $display("FAIL seen '%s'", seen);
  end
endmodule
`resetall

// ==== sv_uvm_analysis_imp_decl_write ====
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
`resetall

// ==== sv_uvm_analysis_imp_write_resolution ====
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
`resetall

// ==== sv_uvm_object_copy_user_do_copy ====
// IEEE 1800.2-2020 5.3.8.1, 5.3.8.2: copy(rhs) copies rhs into the object
// through do_copy, the user hook a derived class overrides; a class derived
// from that one inherits the override. Each copy() runs the most derived
// do_copy once (IEEE 1800-2023 8.20). Expected values from the LRM and
// Vivado xsim 2025.2.1.
`include "uvm_macros.svh"
import uvm_pkg::*;

class sv_uocu_item extends uvm_object;
  int a;
  int copies;
  function new(string name = "sv_uocu_item");
    super.new(name);
  endfunction
  virtual function void do_copy(uvm_object rhs);
    sv_uocu_item other;
    super.do_copy(rhs);
    void'($cast(other, rhs));
    a = other.a;
    copies++;
  endfunction
endclass

class sv_uocu_derived extends sv_uocu_item;
  int b;
  function new(string name = "sv_uocu_derived");
    super.new(name);
  endfunction
  virtual function void do_copy(uvm_object rhs);
    sv_uocu_derived other;
    super.do_copy(rhs);
    void'($cast(other, rhs));
    b = other.b;
  endfunction
endclass

module sv_uvm_object_copy_user_do_copy;
  initial begin
    static sv_uocu_item x = new("x");
    static sv_uocu_item y = new("y");
    static sv_uocu_derived p = new("p");
    static sv_uocu_derived q = new("q");
    y.a = 5;
    x.copy(y);
    q.a = 7;
    q.b = 9;
    p.copy(q);
    if (x.a == 5 && x.copies == 1 && p.a == 7 && p.b == 9 && p.copies == 1)
      $display("PASS");
    else
      $display("FAIL x.a=%0d x.copies=%0d p.a=%0d p.b=%0d p.copies=%0d",
        x.a, x.copies, p.a, p.b, p.copies);
  end
endmodule
`resetall
