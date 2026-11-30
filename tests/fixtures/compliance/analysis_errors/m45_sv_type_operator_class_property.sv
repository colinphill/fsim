// fsim-expect: FSIM-SV-SEM-482 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: the expression of a type operator "shall not contain
// any hierarchical references or references to elements of dynamic
// objects": h.nib is a property of a class object reached through a handle
// (Vivado xsim 2025.2.1 reports VRFC 10-2162 for it).
class C;
  bit [3:0] nib;
endclass
module top;
  C h = new;
  var type(h.nib) n;
  initial n = 4'hf;
endmodule
