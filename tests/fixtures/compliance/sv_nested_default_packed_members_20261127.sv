// fsim: top=sv_nested_default_packed_members_20261127
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9.2, 10.9.1, 6.11.1: a `default:` value applies to each
// member or element not otherwise set; a member or element of a packed
// structure type, which is no simple bit vector type and not the type of
// the value, takes it member by member. In '{default: 2} both members of
// the packed structure in_t (a, b) become 2, in an unpacked structure
// member (u.i) and in the elements of an unpacked array (ar), by an
// assignment and by a declaration's initializer. Values verified on
// Vivado xsim 2025.2.1.
module sv_nested_default_packed_members_20261127;
  typedef struct packed { logic [1:0] a; logic [3:0] b; } in_t;
  typedef struct { in_t i; logic [4:0] c; } uo_t;
  typedef in_t arr_t [2];
  uo_t u;
  arr_t ar;
  uo_t ui = '{default: 2};
  arr_t ari = '{default: 2};
  initial begin
    u = '{default: 2};
    ar = '{default: 2};
    #1;
    if (u.i.a === 2'd2 && u.i.b === 4'd2 && u.c === 5'd2
        && ar[0].a === 2'd2 && ar[0].b === 4'd2
        && ar[1].a === 2'd2 && ar[1].b === 4'd2
        && ui.i.a === 2'd2 && ui.i.b === 4'd2 && ui.c === 5'd2
        && ari[0].a === 2'd2 && ari[0].b === 4'd2
        && ari[1].a === 2'd2 && ari[1].b === 4'd2)
      $display("PASS");
    else
      $display("FAIL C %0d %0d %0d D %0d %0d %0d %0d Ci %0d %0d %0d Di %0d %0d %0d %0d",
        u.i.a, u.i.b, u.c, ar[0].a, ar[0].b, ar[1].a, ar[1].b,
        ui.i.a, ui.i.b, ui.c, ari[0].a, ari[0].b, ari[1].a, ari[1].b);
  end
endmodule
