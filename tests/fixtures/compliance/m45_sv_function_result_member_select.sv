// fsim: top=m45_sv_function_result_member_select
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2, 13.4, 8.4: a function returning a structure returns
// its value, and a member is selected from the call's result (`f().a`):
// packed and unpacked structures, a nested member (`f().in.x`), from a
// module function and from a class method (F-K-SV71); a class method
// returning an unpacked structure (`return v;`, F-K-SV72). Values verified
// on Vivado xsim 2025.2.1; the sum is unsigned (11.8.2), so the byte -2
// zero-extends to 254. Each selection calls its function once (13.4.1):
// `calls` counts the calls of fc(), whose result `fc().in.x` selects from;
// an unpacked member (`fu().in`) is a whole structure value.
typedef struct packed { logic [3:0] a; logic [7:0] b; } frm_p_t;
typedef struct { int x; byte y; } frm_in_t;
typedef struct { int a; frm_in_t in; } frm_u_t;
class frm_k;
  frm_u_t v;
  frm_p_t p;
  function frm_u_t get(); return v; endfunction
  function frm_p_t getp(); return p; endfunction
endclass
module m45_sv_function_result_member_select;
  frm_p_t gp;
  frm_u_t gu, t, s;
  frm_k k;
  int sum, calls, w;
  frm_in_t whole;
  function frm_p_t fp(); return gp; endfunction
  function frm_u_t fc(); calls++; return gu; endfunction
  function frm_u_t fu(); return gu; endfunction
  initial begin
    gp = '{a: 4'h3, b: 8'h21};
    gu.a = 5; gu.in.x = 6; gu.in.y = -2;
    k = new;
    k.v.a = 11; k.v.in.x = 12; k.v.in.y = 3;
    k.p = '{a: 4'h9, b: 8'h7e};
    t = fu();
    s = k.get();
    w = fc().in.x + fc().a;
    whole = fu().in;
    sum = fp().a + fu().a + fu().in.x + fu().in.y + k.get().a
        + k.get().in.x + k.getp().a + k.getp().b;
    if (fp().a == 4'h3 && fp().b == 8'h21 && fu().a == 5 && fu().in.x == 6
        && fu().in.y == -2 && t.in.x == 6 && s.a == 11 && s.in.y == 3
        && k.get().in.x == 12 && k.getp().a == 4'h9 && k.getp().b == 8'h7e
        && sum == 426 && calls == 2 && w == 11 && whole.x == 6
        && whole.y == -2)
      $display("PASS");
    else
      $display("FAIL fp.a=%0d fu.a=%0d fu.in.x=%0d fu.in.y=%0d s.a=%0d get.in.x=%0d getp.a=%0d getp.b=%0d sum=%0d calls=%0d w=%0d whole.x=%0d",
        fp().a, fu().a, fu().in.x, fu().in.y, s.a, k.get().in.x, k.getp().a,
        k.getp().b, sum, calls, w, whole.x);
  end
endmodule
