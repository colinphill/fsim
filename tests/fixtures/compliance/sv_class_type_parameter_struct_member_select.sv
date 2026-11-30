// fsim: top=sv_class_type_parameter_struct_member_select
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 7.2, 6.18: a property declared with a class type
// parameter has the type the specialization binds, here a structure type:
// its members are selected through the handle (`e.v.a`) whether the actual
// is written (`E#(u_t)`, unpacked) or taken from the parameter's default
// (`D` with V = s_t, packed), and `$bits` of the property is the
// structure's width. Expected values from the LRM and Vivado xsim 2025.2.1.
typedef struct { int a; byte b; } sv_ctps_u_t;
typedef struct packed { logic [3:0] a; logic [7:0] b; } sv_ctps_s_t;

class sv_ctps_e #(type V = int);
  V v;
endclass

class sv_ctps_d #(type V = sv_ctps_s_t);
  V v;
endclass

module sv_class_type_parameter_struct_member_select;
  sv_ctps_e #(sv_ctps_u_t) e;
  sv_ctps_d d;
  initial begin
    e = new;
    d = new;
    e.v.a = 7;
    e.v.b = 3;
    d.v.a = 4'h5;
    d.v.b = 8'h3c;
    if (e.v.a == 7 && e.v.b == 3 && d.v.a == 4'h5 && d.v.b == 8'h3c
        && d.v == 12'h53c && $bits(d.v) == 12)
      $display("PASS");
    else
      $display("FAIL e.v.a=%0d e.v.b=%0d d.v=%h bits=%0d", e.v.a, e.v.b,
        d.v, $bits(d.v));
  end
endmodule
