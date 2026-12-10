// SPDX-License-Identifier: Apache-2.0
// Two instances of one module specialization whose functions read the
// instance's own objects (a port and a module variable, IEEE 1800-2023
// 13.4, 23.8): each instance's processes must call its own function, never
// the other instance's (a process lowered for one instance and replayed for
// the other did, b reading a's port). A package function names no instance
// object and is one program for both. The expected values are Vivado xsim
// 2025.2.1's.
package mfi_pkg;
  function automatic logic [3:0] swap(input logic [3:0] a);
    return {a[1:0], a[3:2]};
  endfunction
endpackage

module mfi_leaf #(parameter logic [3:0] MASK = 4'h1) (
  input logic [3:0] v,
  input logic [3:0] k,
  output logic [3:0] o,
  output logic [3:0] p,
  output logic [3:0] q
);
  logic [3:0] state;
  function automatic logic [3:0] with_port(input logic [3:0] a);
    return a ^ k ^ MASK;
  endfunction
  function automatic logic [3:0] with_state(input logic [3:0] a);
    return a + state;
  endfunction
  assign state = k + 4'h3;
  always_comb o = with_port(v);
  always_comb p = with_state(v);
  always_comb q = mfi_pkg::swap(v ^ k);
endmodule

module top;
  logic [3:0] oa, pa, qa, ob, pb, qb;
  mfi_leaf a (.v(4'h1), .k(4'h2), .o(oa), .p(pa), .q(qa));
  mfi_leaf b (.v(4'h1), .k(4'h4), .o(ob), .p(pb), .q(qb));
  initial begin
    #1;
    $display("inl mfi a o=%h p=%h q=%h", oa, pa, qa);
    $display("inl mfi b o=%h p=%h q=%h", ob, pb, qb);
  end
endmodule
