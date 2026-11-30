// fsim-expect: FSIM-SV-SEM-484 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 18.5.10: "Only random variables are allowed, i.e., they
// shall be rand" in a solve-before ordering: payload is not random
// (F-K-SV62; Vivado xsim 2025.2.1: VRFC 10-9234 once the class is
// randomized).
class C;
  int payload;
  rand bit [1:0] choice;
  constraint order {
    payload < 4;
    solve payload before choice;
  }
endclass
module top;
endmodule
