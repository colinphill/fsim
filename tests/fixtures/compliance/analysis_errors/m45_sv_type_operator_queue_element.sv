// fsim-expect: FSIM-SV-SEM-482 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: q[0] is an element of a dynamic object (a queue,
// 7.10), which the expression of a type operator shall not reference
// (Vivado xsim 2025.2.1 reports VRFC 10-2162 for it).
module top;
  int q[$];
  var type(q[0]) e;
  initial e = 1;
endmodule
