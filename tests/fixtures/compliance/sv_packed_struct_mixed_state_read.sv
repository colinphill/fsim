// fsim: top=sv_packed_struct_mixed_state_read std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2.1: a packed structure with any 4-state member is a
// 4-state vector as a whole; reading one of its 2-state members converts
// the stored bits from 4-state to 2-state (x and z read as 0), and writing
// one converts from 2-state to 4-state. Values verified on Vivado xsim
// 2025.2.1.
module sv_packed_struct_mixed_state_read;
  typedef struct packed { bit [3:0] b; logic [3:0] l; } mix_t;
  typedef struct packed { mix_t m; bit z; } nest_t;
  mix_t m;
  nest_t n;
  bit [3:0] r;
  logic [3:0] q;
  initial begin
    m = 'x;
    if (m !== 8'bxxxxxxxx)
      $fatal(1, "whole value: %b", m);
    if (m.b !== 4'b0000 || m.l !== 4'bxxxx)
      $fatal(1, "member reads: %b %b", m.b, m.l);
    r = m.b;
    q = m.b;
    if (r !== 4'b0000 || q !== 4'b0000)
      $fatal(1, "2-state member assigned: %b %b", r, q);
    if (m.b + 4'd0 !== 4'b0000)
      $fatal(1, "2-state member operand: %b", m.b + 4'd0);
    m.b = 4'b1010;
    if (m !== 8'b1010xxxx)
      $fatal(1, "2-state member written: %b", m);
    n = 'x;
    if (n.m.b !== 4'b0000 || n.z !== 1'b0 || n.m.l !== 4'bxxxx)
      $fatal(1, "nested member reads: %b %b %b", n.m.b, n.z, n.m.l);
    $display("PASS");
  end
endmodule
