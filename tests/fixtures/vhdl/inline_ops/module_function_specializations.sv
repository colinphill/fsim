// SPDX-License-Identifier: Apache-2.0
// Module functions shared per specialization (owner 12-10, C2): a function
// at the top of a module whose body names only parameters and its own
// declarations is one program for every instance of the specialization;
// one naming more of the instance (a static local's storage, a port
// through another function) stays the instance's own
// (IEEE 1800-2023 13.4, 13.4.2, 23.8). Three instances: a and b
// one specialization, c another. A function that triggers the module's
// named event triggers its own instance's (Fable C3 audit S6: hits=2 in
// each instance). The expected values are Vivado xsim 2025.2.1's.
module mfs_leaf #(parameter logic [7:0] MASK = 8'h0f) (
  input logic [7:0] v,
  input logic [7:0] k,
  output logic [7:0] o,
  output logic [7:0] n
);
  function automatic logic [7:0] masked(input logic [7:0] a);
    logic [7:0] t;
    t = a ^ MASK;
    return {t[3:0], t[7:4]};
  endfunction
  function automatic logic [7:0] with_port(input logic [7:0] a);
    return a + k;
  endfunction
  function automatic logic [7:0] nested(input logic [7:0] a);
    return with_port(a) ^ MASK;
  endfunction
  function automatic int bump();
    static int count = 0;
    count = count + 1;
    return count;
  endfunction
  event ev;
  int hits = 0;
  function automatic logic [7:0] fire(input logic [7:0] a);
    -> ev;
    return a;
  endfunction
  always @(ev) hits = hits + 1;
  always_comb o = masked(v);
  always_comb n = nested(v);
  initial begin : show
    int first, second;
    #2;
    first = bump();
    second = bump();
    void'(fire(v));
    #1;
    void'(fire(v));
    #1;
    $display("inl mfs %m o=%h n=%h bump=%0d,%0d hits=%0d", o, n, first, second, hits);
  end
endmodule

module top;
  logic [7:0] oa, na, ob, nb, oc, nc;
  mfs_leaf a (.v(8'h12), .k(8'h01), .o(oa), .n(na));
  mfs_leaf b (.v(8'h34), .k(8'h02), .o(ob), .n(nb));
  mfs_leaf #(.MASK(8'hf0)) c (.v(8'h12), .k(8'h03), .o(oc), .n(nc));
endmodule
