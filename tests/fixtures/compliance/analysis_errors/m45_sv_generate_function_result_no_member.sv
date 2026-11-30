// fsim-expect: FSIM-SV-SEM-485 once
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.9, 27.3, 7.2, 13.4.1: inside the generate block, `f`
// names the block's own function, which hides the module's: `f().c` is a
// member of the block's structure (no error), and `f().z` names no member of
// it, reported once at compile. Vivado xsim 2025.2.1 reports `z` only (at
// xelab, VRFC 10-2991).
module top;
  typedef struct { int a; } fgn_a_t;
  typedef struct { int c; int a; } fgn_c_t;
  function fgn_a_t f(); f.a = 3; endfunction
  int r, q;
  if (1) begin : g
    function fgn_c_t f(); fgn_c_t t; t.c = 17; return t; endfunction
    initial begin r = f().c; q = f().z; end
  end
endmodule
