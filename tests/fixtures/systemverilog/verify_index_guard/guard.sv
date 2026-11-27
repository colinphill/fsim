// SPDX-License-Identifier: Apache-2.0
// Classes with constraints, a parameterized base class and a package, for the
// owner guards of verify mode (FSIM_VERIFY_LOOKUP_CORRUPT, fsim.verify-index-guard-*):
// the class specialization index, the HIR unit and class maps and the class
// identity by scope map all have entries here.
package guard_pkg;
  class base #(type T = int);
    rand T value;
    rand int items[];
    constraint c_value { value > 0; items.size > 1; }
  endclass

  class derived extends base #(int);
    rand int other;
    constraint c_other { other < value; }
  endclass
endpackage

module top;
  import guard_pkg::*;
  derived d = new;
  initial begin
    if (d.randomize()) $display("randomized");
    else $display("failed");
  end
endmodule
