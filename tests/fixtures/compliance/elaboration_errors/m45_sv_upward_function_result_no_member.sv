// fsim-expect: FSIM-ELAB-SVSELECT-002 top=top
// fsim-expect-text: the result of 'fu' has no member 'nosuch'
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.8, 7.2: `fu` is declared in no scope of the child, so
// the upward hierarchical search finds the instantiating module's function,
// which only elaboration knows: its result (the structure fuw_u_t) has no
// member `nosuch`, which elaboration reports. Vivado xsim 2025.2.1 rejects
// it at xelab too (VRFC 10-2991).
typedef struct { int a; } fuw_u_t;
module fuw_child;
  int x;
  initial x = fu().nosuch;
endmodule
module top;
  function fuw_u_t fu(); fu.a = 1; endfunction
  fuw_child c ();
endmodule
