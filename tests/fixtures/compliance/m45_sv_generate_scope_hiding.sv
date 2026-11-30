// fsim: top=m45_sv_generate_scope_hiding
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 27.3, 6.21, 13.4.1: a declaration of a generate block hides
// a module declaration of the same name within the block, for every kind
// of storage: an unpacked structure (`s`), a string (`t`), a queue (`q`),
// and a function (`f`) whose result is a structure of another type than
// the hidden function's (the block's `f` sets its result's members by
// name). The module's own objects keep their values. Values verified on
// Vivado xsim 2025.2.1.
module m45_sv_generate_scope_hiding;
  typedef struct { int a; } gsh_a_t;
  typedef struct { int c; int a; } gsh_c_t;
  gsh_a_t s;
  string t = "outer";
  int q[$] = '{1};
  function gsh_a_t f(); f.a = 3; endfunction
  int inner_c, inner_a, inner_q, f_c, f_a;
  string inner_t;
  if (1) begin : g
    gsh_c_t s;
    string t = "inner";
    int q[$] = '{4, 5};
    function gsh_c_t f(); f.c = 17; f.a = 5; endfunction
    initial begin
      gsh_c_t r;
      s.c = 7; s.a = 8;
      r = f();
      #1;
      inner_c = s.c; inner_a = s.a; inner_t = t; inner_q = q.size();
      f_c = r.c; f_a = r.a;
    end
  end
  initial begin
    gsh_a_t m;
    s.a = 3;
    m = f();
    #2;
    if (inner_c == 7 && inner_a == 8 && inner_t == "inner" && inner_q == 2
        && f_c == 17 && f_a == 5 && s.a == 3 && t == "outer" && q.size() == 1
        && m.a == 3)
      $display("PASS");
    else
      $display("FAIL c=%0d a=%0d t=%s q=%0d fc=%0d fa=%0d s.a=%0d t=%s q=%0d m.a=%0d",
        inner_c, inner_a, inner_t, inner_q, f_c, f_a, s.a, t, q.size(), m.a);
  end
endmodule
