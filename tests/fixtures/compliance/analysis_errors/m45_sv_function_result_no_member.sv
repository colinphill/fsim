// fsim-expect: FSIM-SV-SEM-485 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2, 13.4.1, 23.9: `fu()` names the module's function,
// whose result is the structure frn_u_t; it has no member `nosuch`, which
// compile reports (the module is never instantiated by another: no
// elaboration is needed to know the result type). Vivado xsim 2025.2.1
// rejects it too (at xelab, VRFC 10-2991).
typedef struct { int a; } frn_u_t;
module top;
  int x;
  function frn_u_t fu(); fu.a = 1; endfunction
  initial x = fu().nosuch;
endmodule
