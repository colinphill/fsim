// fsim-expect: FSIM-SV-SEM-424 top=t stage=compile only
// fsim-expect-text: which is not a packed type (IEEE 1800-2023 7.4.1)
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.4.1, A.2.2.1: packed dimensions follow only an integer
// vector type, a packed structure or union, an enumeration or a type name;
// int, an integer type of predefined width, takes none. The declaration is reported once, with no error
// following from it. Vivado xsim 2025.2.1 xvlog rejects it
// (VRFC 10-3184 cannot have packed dimensions of type).
module t;
  function void f(int [1:0] a); endfunction
  initial $display("PASS");
endmodule
