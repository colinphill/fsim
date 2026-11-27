// fsim: top=sv_pattern_default_nested_packed std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9.2: default:value applies the type and default keys
// recursively to an unmatched member of a structure type, packed ones
// included, and to the elements of an unmatched array member by the array
// rules (10.9.1); it is assigned whole only to a simple bit vector, a
// member whose type matches the value's self-determined type, or a member
// that is no array or structure. Values verified on Vivado xsim 2025.2.1.
module sv_pattern_default_nested_packed;
  typedef struct packed { logic [1:0] a; logic [3:0] b; } in_t;
  typedef struct packed { in_t i; logic [4:0] c; } out_t;
  typedef struct packed { logic [1:0][3:0] m; logic c; } pa_t;
  out_t o;
  pa_t pm;
  out_t oi = '{default: 2};
  initial begin
    o = '{default: 2};
    if (o.i.a !== 2'd2 || o.i.b !== 4'd2 || o.c !== 5'd2)
      $fatal(1, "default not applied to the packed structure member: %0d%0d%0d", o.i.a, o.i.b, o.c);
    o = '{c: 1, default: 2};
    if (o.i.a !== 2'd2 || o.i.b !== 4'd2 || o.c !== 5'd1)
      $fatal(1, "default with a member key: %0d%0d%0d", o.i.a, o.i.b, o.c);
    pm = '{default: 1};
    if (pm.m !== 8'h11 || pm.c !== 1'b1)
      $fatal(1, "default not applied to the packed array elements: %h %0d", pm.m, pm.c);
    o = '{i: in_t'(6'h3f), default: 2};
    if (o.i.a !== 2'd3 || o.i.b !== 4'd15 || o.c !== 5'd2)
      $fatal(1, "member key with default: %0d%0d%0d", o.i.a, o.i.b, o.c);
    o = '{default: in_t'(6'h25)};
    if (o.i.a !== 2'd2 || o.i.b !== 4'd5 || o.c !== 5'd5)
      $fatal(1, "default of the member's own type: %0d%0d%0d", o.i.a, o.i.b, o.c);
    #1;
    if (oi.i.a !== 2'd2 || oi.i.b !== 4'd2 || oi.c !== 5'd2)
      $fatal(1, "default in a variable initializer: %0d%0d%0d", oi.i.a, oi.i.b, oi.c);
    $display("PASS");
  end
endmodule
