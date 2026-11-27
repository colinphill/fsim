// fsim: top=sv_type_parameter_scoped_struct_members_20261125
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 7.2, 7.3.1, 10.9.2, 11.4.14, 6.24.1: the members of
// a structure or union selected through a class scope (`V::out_t`, V a type
// parameter bound to P#(W, T)) are typed in that specialization of P
// wherever they are read: nested member selects, also through a typedef of
// a structure, member writes, named, positional and default assignment
// patterns, streaming, casts, a packed union, an unpacked structure, and a
// structure parameter's members, also selected hierarchically. Instance x
// binds P#(4, logic [1:0]), instance y P#(6, logic [2:0]).
// Values checked on Vivado xsim 2025.2.1.
class P #(int W = 4, type T = logic);
  typedef logic [W-1:0] word_t;
  typedef struct packed { T a; word_t b; } in_t;
  typedef struct packed { in_t i; logic [W:0] c; } out_t;
  typedef union packed { word_t w; logic [W-1:0] v; } u_t;
  typedef struct { T a; word_t b; logic [W:0] c; } d_t;
  typedef struct { T a = '1; word_t b = W; } di_t;
  typedef in_t al_t;
  typedef struct packed { al_t j; logic [1:0] k; } wrap_t;
endclass

module sv_type_parameter_scoped_struct_members_m
    #(type V = P#(4, logic [1:0]), bit WIDE = 0) ();
  typedef V::out_t ot_t;
  localparam V::out_t LP = '{i: '{a: 1, b: 2}, c: 3};
  V::out_t o;
  V::u_t u;
  V::d_t d;
  V::di_t di;
  V::in_t s;
  V::wrap_t w;
  logic [31:0] v;
  int errors;

  task automatic check(input int id, input logic [31:0] got,
      input logic [31:0] narrow, input logic [31:0] wide);
    if (got !== (WIDE ? wide : narrow)) begin
      errors++;
      $display("FAIL %m case %0d: %h, expected %h", id, got,
        WIDE ? wide : narrow);
    end
  endtask

  initial begin
    #0;
    // $bits of selected members (7.2.1).
    check(1, $bits(o), 11, 16);
    check(2, $bits(u), 4, 6);
    check(3, $bits(o.i), 6, 9);
    check(4, $bits(o.i.b), 4, 6);
    check(5, $bits(o.c), 5, 7);
    check(6, $bits(o.i.a), 2, 3);
    check(7, $bits(d.a), 2, 3);
    check(8, $bits(d.b), 4, 6);
    check(9, $bits(d.c), 5, 7);
    check(10, $bits(w), 8, 11);
    check(11, $bits(w.j), 6, 9);
    check(12, $bits(w.j.b), 4, 6);
    // Member writes and reads.
    o = '0;
    o.i.b = '1;
    check(13, o, 'h1e0, 'h1f80);
    o.c = 5'h3;
    o.i.a = '1;
    check(14, o, 'h7e3, 'hff83);
    o = '1;
    o.i.b = '0;
    check(15, o.i, 'h30, 'h1c0);
    check(16, o.i.a, 3, 7);
    check(17, o.i.b, 0, 0);
    check(18, o.c, 'h1f, 'h7f);
    // Assignment patterns (10.9.2).
    o = '{i: '{a: 1, b: 2}, c: 3};
    check(19, o, 'h243, 'h2103);
    o = '{'{3, 1}, 2};
    check(20, o, 'h622, 'h6082);
    s = '{default: 1};
    check(21, s, 'h11, 'h41);
    // Streaming (11.4.14) and casts (6.24.1).
    o = '{i: '{a: 1, b: 2}, c: 3};
    v = {>>{o}};
    check(22, v, 'h48600000, 'h21030000);
    {>>{o}} = 20'hABCDE;
    check(23, o, 'h55e, 'habcd);
    check(24, o.i.b, 'ha, 'h17);
    v = 32'h12345;
    o = ot_t'(v);
    check(25, o, 'h345, 'h2345);
    check(26, o.i, 'h1a, 'h46);
    check(27, o.c, 'h5, 'h45);
    o = '{i: '{a: 1, b: 2}, c: 3};
    v = ot_t'(o);
    check(28, v, 'h243, 'h2103);
    // An unpacked structure and its member defaults (7.2.2).
    d = '{a: 1, b: 2, c: 3};
    check(29, d.a, 1, 1);
    check(30, d.b, 2, 2);
    check(31, d.c, 3, 3);
    d.b = '1;
    d.a = '1;
    check(32, d.a, 3, 7);
    check(33, d.b, 'hf, 'h3f);
    check(34, d.c, 3, 3);
    check(35, di.a, 3, 7);
    check(36, di.b, 4, 6);
    // A member whose type is a typedef of a structure.
    w = '1;
    w.j.a = '0;
    check(37, w, 'h3f, 'hff);
    check(38, w.j, 'hf, 'h3f);
    check(39, w.j.b, 'hf, 'h3f);
    // A packed union (7.3.1).
    u = '0;
    u.v = '1;
    check(40, u, 'hf, 'h3f);
    check(41, u.w, 'hf, 'h3f);
    // A structure parameter's members.
    check(42, LP, 'h243, 'h2103);
    check(43, LP.i, 'h12, 'h42);
    check(44, LP.i.b, 2, 2);
    check(45, LP.c, 3, 3);
  end
endmodule

module sv_type_parameter_scoped_struct_members_20261125;
  sv_type_parameter_scoped_struct_members_m x ();
  sv_type_parameter_scoped_struct_members_m
      #(.V(P#(6, logic [2:0])), .WIDE(1)) y ();
  initial begin
    #1;
    if (x.errors == 0 && y.errors == 0 && x.LP.i.b == 2 && y.LP.i.b == 2
        && y.LP.c == 3)
      $display("PASS");
    else
      $display("FAIL x=%0d y=%0d hier=%h/%h/%h", x.errors, y.errors,
        x.LP.i.b, y.LP.i.b, y.LP.c);
  end
endmodule
