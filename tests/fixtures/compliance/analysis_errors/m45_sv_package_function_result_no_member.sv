// fsim-expect: FSIM-SV-SEM-485 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2, 13.4.1, 26.3: `mk()` is the package function the
// module imports by name; its result type fpn_s_t (not imported) is
// resolved in the package, and has no member `w`, which compile reports.
// Vivado xsim 2025.2.1 rejects it too (at xelab, VRFC 10-2991).
package fpn_pkg;
  typedef struct { int v; } fpn_s_t;
  function fpn_s_t mk(); mk.v = 2; endfunction
endpackage
module top;
  import fpn_pkg::mk;
  int x;
  initial x = mk().w;
endmodule
