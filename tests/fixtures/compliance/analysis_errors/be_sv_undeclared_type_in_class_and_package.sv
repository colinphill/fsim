// fsim-expect: FSIM-SV-SEM-418
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.18 and 26.3: a type identifier names a declared type. A
// package function's return type, a compilation-unit class method's return
// type and a method local here name NOPE_T, which nothing declares.
// (Vivado xsim 2025.2.1 rejects each use.)
package P;
  function NOPE_T f();
    return 1;
  endfunction
endpackage
class C;
  function NOPE_T g();
    NOPE_T v;
    return v;
  endfunction
endclass
module top;
  C c;
  initial $display("%0d", P::f());
endmodule
