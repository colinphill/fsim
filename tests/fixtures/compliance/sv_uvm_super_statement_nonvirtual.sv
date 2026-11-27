// fsim: top=sv_uvm_super_statement_nonvirtual
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.15, 8.20: `super.do_copy(rhs);` in an override of a
// virtual method of a UVM library class (IEEE 1800.2-2020 5.3.8.2) runs the
// library method itself, never the override of the object's class: the
// override body runs once per call. Expected values from the LRM and
// Vivado xsim 2025.2.1.
import uvm_pkg::*;

class sv_usn_item extends uvm_object;
  int a;
  int copies;
  function new(string name = "sv_usn_item");
    super.new(name);
  endfunction
  virtual function void do_copy(uvm_object rhs);
    sv_usn_item other;
    super.do_copy(rhs);
    void'($cast(other, rhs));
    a = other.a;
    copies++;
  endfunction
endclass

module sv_uvm_super_statement_nonvirtual;
  initial begin
    static int failures = 0;
    static sv_usn_item x = new("x");
    static sv_usn_item y = new("y");
    y.a = 5;
    x.do_copy(y);
    if (x.a != 5 || x.copies != 1) begin
      failures++; $display("FAIL a=%0d copies=%0d", x.a, x.copies);
    end
    y.a = 9;
    x.do_copy(y);
    if (x.a != 9 || x.copies != 2) begin
      failures++; $display("FAIL a=%0d copies=%0d", x.a, x.copies);
    end
    if (failures == 0) $display("PASS");
  end
endmodule
