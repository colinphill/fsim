// fsim: top=m45_sv_function_result_member_scope
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2, 13.4.1, 23.9, 26.3, 27.3: a member selected from a
// plain function call's result is a member of the type the function is
// declared with, resolved where the function is declared: a package
// function imported by name whose structure type the caller does not
// import (`mk().v`), a function of the compilation unit (`cu().w`), and the
// module's own function (`f().a`). (A generate block's function of the
// same name, which hides it there, is checked at compile by
// analysis_errors/m45_sv_generate_function_result_no_member.sv; lowering
// it is found item F-K-SV75.) Values verified on Vivado xsim 2025.2.1.
package fsc_pkg;
  typedef struct { int v; byte k; } fsc_s_t;
  function fsc_s_t mk(int i);
    mk.v = i; mk.k = 8'(i + 1);
  endfunction
endpackage
typedef struct packed { logic [7:0] w; logic [7:0] z; } fsc_cu_t;
function fsc_cu_t cu();
  cu.w = 8'h21; cu.z = 8'h43;
endfunction
module m45_sv_function_result_member_scope;
  import fsc_pkg::mk;
  typedef struct { int a; } fsc_a_t;
  function fsc_a_t f(); f.a = 3; endfunction
  int r_mk, r_k, r_cu, r_mod;
  initial begin
    r_mk = mk(40).v;
    r_k = mk(40).k;
    r_cu = cu().w + cu().z;
    r_mod = f().a;
    #1;
    if (r_mk == 40 && r_k == 41 && r_cu == 'h64 && r_mod == 3)
      $display("PASS");
    else
      $display("FAIL mk=%0d k=%0d cu=%0d mod=%0d", r_mk, r_k, r_cu, r_mod);
  end
endmodule
