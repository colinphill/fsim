// fsim-expect: FSIM-SV-SEM-481 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: "when it is used in a variable declaration, it shall
// be preceded by the var keyword": `type(x) y;` declares a variable through
// a type reference without `var`. Vivado xsim 2025.2.1 accepts it; fsim
// follows the normative rule (owner Q-m45-23).
module top;
  int x;
  type(x) y;
  initial y = x;
endmodule
