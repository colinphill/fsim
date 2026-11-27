// fsim: top=sv_packed_struct_mixed_state_init std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.2.1, 6.8 Table 6-7: a packed structure with any 4-state
// member is 4-state as a whole; a static variable of it starts all x, its
// 2-state members included (a 2-state member reads that x as 0). One whose
// members are all 2-state starts all 0. Values verified on Vivado xsim
// 2025.2.1.
module sv_packed_struct_mixed_state_init;
  typedef struct packed { bit [3:0] b; logic [3:0] l; } mix_t;
  typedef struct packed { int i; byte y; } two_t;
  typedef struct packed { mix_t m; bit z; } nest_t;
  typedef union packed { bit [7:0] b; logic [7:0] l; } un_t;
  mix_t m;
  two_t t;
  nest_t n;
  un_t u;
  mix_t ma [2];
  initial begin
    if (m !== 8'bxxxxxxxx) $fatal(1, "A %b", m);
    if (m.b !== 4'b0000 || m.l !== 4'bxxxx) $fatal(1, "B %b %b", m.b, m.l);
    if (t !== 40'h0) $fatal(1, "C %h", t);
    if (n !== 9'bxxxxxxxxx) $fatal(1, "D %b", n);
    if (u !== 8'bxxxxxxxx) $fatal(1, "E %b", u);
    if (ma[1] !== 8'bxxxxxxxx) $fatal(1, "F %b", ma[1]);
    $display("PASS");
  end
endmodule
