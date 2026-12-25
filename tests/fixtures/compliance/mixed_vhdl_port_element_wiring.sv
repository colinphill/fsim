// fsim: top=mixed_vhdl_port_element_wiring before=mixed_vhdl_port_element_wiring_block.vhd.in
// SPDX-License-Identifier: Apache-2.0
// IEEE 1076-2008 6.5.7.1, 14.7.3.2, 14.7.3.3 in a mixed design: a VHDL
// formal associated with an element of its actual follows (in) or drives
// (out) the element in the same simulation cycle. The SystemVerilog top
// starts the VHDL block, which checks the deltas itself.
module mixed_vhdl_port_element_wiring;
  reg go = 1'b0;
  wire [3:0] lane1;
  mixed_vhdl_port_element_wiring_block block (.go(go), .lane1(lane1));
  initial begin
    #1 go = 1'b1;
    #5;
    if (lane1 !== 4'h6) $display("FAIL lane1=%h", lane1);
    $finish;
  end
endmodule

module mixed_vhdl_vector_parameters #(
  parameter logic [7:0] u = 1, parameter logic signed [3:0] s = 1,
  parameter int sw = 1, parameter logic [3:0] v = 1, parameter nv = 1,
  parameter logic [3:0] ov = 1, parameter logic [3:0] lit = 1,
  parameter bit [4:0] b = 1, parameter logic [99:0] w = 1,
  parameter string t = "a", parameter int i = 1) ();
  initial begin
    if (u !== 8'hf1) $display("FAIL unsigned generic %b", u);
    if (s !== 4'b1010 || sw !== -6) $display("FAIL signed generic %b %0d", s, sw);
    if (v !== 4'b1100 || nv !== 4'b0011) $display("FAIL std_logic_vector generic %b %b", v, nv);
    if (ov !== 4'b11x0 || lit !== 4'b1z0x) $display("FAIL nine-valued generic %b %b", ov, lit);
    if (b !== 5'b10110) $display("FAIL bit_vector generic %b", b);
    if (w !== {1'b1, 99'd8}) $display("FAIL wide generic %h", w);
    if (t != "10" || i !== -5) $display("FAIL string and integer generics %s %0d", t, i);
  end
endmodule
