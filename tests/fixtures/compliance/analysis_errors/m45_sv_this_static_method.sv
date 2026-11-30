// fsim-expect: FSIM-SV-SEM-483 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.11, 8.10: `this` is not available in a static method
// (F-K-SV61; Vivado xsim 2025.2.1: VRFC 10-865).
class C;
  int k;
  static function int f();
    return this.k;
  endfunction
endclass
module top;
endmodule
