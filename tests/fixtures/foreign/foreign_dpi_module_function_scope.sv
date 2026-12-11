// SPDX-License-Identifier: Apache-2.0
// A context import called from a module function: u0, u1 and u2 are one
// specialization, so the function is one program for the three (owner
// Q-C2-3); each call's scope is its own instance (IEEE 1800-2023 35.5.3).
`timescale 1ns/1ps
module leaf (input int id);
  import "DPI-C" context function int dpi_who(input int id);
  function automatic int ask(input int v);
    return dpi_who(v);
  endfunction
  initial begin
    int r;
    #(id + 1);
    r = ask(id);
  end
endmodule

module top;
  leaf u0 (.id(0));
  leaf u1 (.id(1));
  leaf u2 (.id(2));
endmodule
