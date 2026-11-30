// fsim-expect: FSIM-SV-SEM-481 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: a type reference declaring a variable "shall be
// preceded by the var keyword"; a class property is a variable (8.3).
// Vivado xsim 2025.2.1 accepts it; fsim follows the normative rule (owner
// Q-m45-23, Q-m45-24).
class C;
  int x;
  type(x) p;
endclass
module top;
  initial begin
    static C c = new;
    c.p = 1;
  end
endmodule
