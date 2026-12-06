// SPDX-License-Identifier: Apache-2.0
//
// Writes through plain `ref` formals bound to whole static variables (IEEE
// 1800-2023 13.5.2): the function updates the variable itself, a write
// through the formal is seen by name during the call (peek), and two formals
// may denote one variable (swapr(v, v)). Not read-only, so never a shared
// contextual program. Output verified on Vivado xsim 2025.2.1.
`timescale 1ns/1ns
package rq;
  function automatic int bump(ref int x);
    x++;
    return x;
  endfunction
  function automatic void setbit(ref logic [7:0] v, input int i);
    v[i] = 1'b1;
  endfunction
endpackage
module top;
  import rq::*;
  int a = 5;
  int b = 10;
  logic [7:0] v = 8'h00;
  logic [7:0] w = 8'h0f;
  int seen;
  // Writes through the formal are visible by name during the call
  // (IEEE 1800-2023 13.5.2).
  function automatic int peek(ref int x);
    x = 42;
    return a;
  endfunction
  function automatic void swapr(ref logic [7:0] p, ref logic [7:0] q);
    logic [7:0] t;
    t = p; p = q; q = t;
  endfunction
  initial begin
    #1;
    $display("ctx bump1=%0d ctx a1=%0d", bump(a), a);
    $display("ctx bump2=%0d ctx a2=%0d", bump(a), a);
    $display("ctx bumpb=%0d ctx b=%0d", bump(b), b);
    setbit(v, 3);
    $display("ctx v1=%h", v);
    setbit(v, 7);
    $display("ctx v2=%h", v);
    seen = peek(a);
    $display("ctx peek=%0d ctx a3=%0d", seen, a);
    swapr(v, w);
    $display("ctx v3=%h ctx w3=%h", v, w);
    swapr(v, v);
    $display("ctx vv=%h", v);
  end
  always @(a) $display("ctx at=%0d ctx t=%0t", a, $time);
endmodule
