// fsim-expect: FSIM-SV-CLASS-034 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.24: "When the return type of the out-of-block
// declaration is defined within the class, the class scope resolution
// operator shall be used to indicate the internal return type." T is a type
// parameter of C, so the definition's return type is written C::T.
// (Vivado xsim 2025.2.1 rejects it: VRFC 10-3691.)
class C #(type T = int);
  extern function T f();
endclass
function T C::f();
  return 0;
endfunction
module top;
  C c;
endmodule
