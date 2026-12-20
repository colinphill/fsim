// fsim-expect: FSIM-SV-SEM-485 once lines=7-21
// fsim-expect: FSIM-SV-SEM-485 once lines=24-36
// SPDX-License-Identifier: Apache-2.0
// Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

// ==== m45_sv_generate_function_result_no_member ====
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

// ==== m45_sv_package_function_result_no_member ====
// IEEE 1800-2023 7.2, 13.4.1, 26.3: `mk()` is the package function the
// module imports by name; its result type fpn_s_t (not imported) is
// resolved in the package, and has no member `w`, which compile reports.
// Vivado xsim 2025.2.1 rejects it too (at xelab, VRFC 10-2991).
package fpn_pkg;
  typedef struct { int v; } fpn_s_t;
  function fpn_s_t mk(); mk.v = 2; endfunction
endpackage
module top_c1;
  import fpn_pkg::mk;
  int x;
  initial x = mk().w;
endmodule
