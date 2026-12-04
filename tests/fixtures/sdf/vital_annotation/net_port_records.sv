// SPDX-License-Identifier: Apache-2.0
// SDF PORT delays of the bits of one input port (IEEE 1364-2005 16.2.4,
// 16.3): the records apply in order of occurrence, and a record of some bits
// of a port replaces an earlier delay of those bits only. u1.a reads n, which
// s drives: 0000 from 0 ns, 1111 at 10 ns, 0000 at 40 ns. The bench prints z1
// (= u1.a) at each change after time zero, whose order of initialization is
// unspecified.
//
// net_port_bits.sdf: a[1] 5 ns, a[0] 3 ns; a[3:2] are not delayed.
//   3 a[0] leaves z: 00z0    5 a[1]: 0000
//  10 a[3:2] at once: 1100   13 a[0]: 1101   15 a[1]: 1111
//  40 a[3:2]: 0011           43 a[0]: 0010   45 a[1]: 0000
// net_port_slice.sdf: a 3 ns, then a[2:1] 7 ns.
//   3 a[3], a[0]: 0zz0       7 a[2:1]: 0000
//  13 a[3], a[0]: 1001       17 a[2:1]: 1111
//  43 a[3], a[0]: 0110       47 a[2:1]: 0000
// net_port_whole.sdf at elaboration, then net_port_bit1.sdf (a[1] 5 ns) at
// simulation: the simulation's file applies after the snapshot's, so a is
// 3 ns but a[1] 5 ns.
//   3 a[3:2], a[0]: 00z0     5 a[1]: 0000
//  13 a[3:2], a[0]: 1101     15 a[1]: 1111
//  43 a[3:2], a[0]: 0010     45 a[1]: 0000
`timescale 1ns/1ns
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
  always @(z1) if ($time > 0) $display("TRACE t=%0t z1=%b", $time, z1);
endmodule
