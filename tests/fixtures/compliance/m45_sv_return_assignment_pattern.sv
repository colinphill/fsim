// fsim: top=m45_sv_return_assignment_pattern
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9, 13.4.1: an assignment pattern in a return statement
// takes the function's return type from that assignment-like context, with
// members that are not constants: a compilation-unit function's packed
// structure, a module function's packed structure and packed array
// (`default:`), an unpacked structure, and a class method's packed
// structure. Values verified on Vivado xsim 2025.2.1.
typedef struct packed { logic [7:0] w; logic [7:0] z; } rap_cu_t;
function automatic rap_cu_t rap_cu(logic [7:0] v);
  return '{w: v, z: v + 8'h01};
endfunction
module m45_sv_return_assignment_pattern;
  typedef struct packed { logic [7:0] w; logic [7:0] z; } m_t;
  typedef logic [3:0][7:0] arr_t;
  typedef struct { int a; string s; } u_t;
  class K;
    int base = 40;
    function m_t get(); return '{w: base[7:0], z: base[7:0] + 8'd2}; endfunction
  endclass
  logic [7:0] v = 8'h11;
  function m_t mf(); return '{w: v, z: v + 8'h11}; endfunction
  function arr_t af(); return '{0: v, default: 8'h5a}; endfunction
  function u_t uf(int n); return '{a: n * 2, s: "x"}; endfunction
  initial begin
    K k;
    m_t m, c;
    rap_cu_t u;
    arr_t a;
    u_t r;
    #1;
    k = new;
    u = rap_cu(v);
    m = mf();
    a = af();
    r = uf(21);
    c = k.get();
    if (u == 16'h1112 && m == 16'h1122 && a == 32'h5a5a5a11 && r.a == 42
        && r.s == "x" && c == 16'h282a)
      $display("PASS");
    else
      $display("FAIL u=%h m=%h a=%h r.a=%0d r.s=%s c=%h", u, m, a, r.a, r.s, c);
  end
endmodule
