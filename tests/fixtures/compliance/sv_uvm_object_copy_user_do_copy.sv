// fsim: top=sv_uvm_object_copy_user_do_copy
// SPDX-License-Identifier: Apache-2.0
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
