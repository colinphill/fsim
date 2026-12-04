// SPDX-License-Identifier: Apache-2.0
// The module input port delays VPI reads after SDF PORT records of a port and
// of some of its bits (IEEE 1800-2023 38.32 vpi_get_delays; IEEE 1364-2005
// 16.2.4, 16.3): foreign_vpi_sdf_port_bits.sdf gives u1.a 3 ns, then a[2:1]
// 7 ns. At 1 ps the plug-in reads the port (the whole-port record, 3 ns) and
// each bit in the order vpi_iterate(vpiBit) returns them, a[3] first: a[3]
// and a[0] 3 ns, a[2] and a[1] 7 ns (the later record of those bits), in
// ticks of 1 ps. z1 follows: a[3] and a[0] at 3 ns after s, a[2:1] at 7 ns.
`timescale 1ns/1ps
module ld(input logic [3:0] a, output logic [3:0] z);
  assign z = a;
endmodule
module top;
  logic [3:0] s = 4'b0000;
  wire [3:0] n;
  assign n = s;
  wire [3:0] z1;
  ld u1(.a(n), .z(z1));
  initial begin
    #10 s = 4'b1111;
    #30 s = 4'b0000;
    #20 $finish;
  end
  always @(z1) if ($time > 0) $display("#c t=%0t z1=%b", $time, z1);
endmodule
