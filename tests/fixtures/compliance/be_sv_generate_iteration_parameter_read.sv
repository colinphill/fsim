// fsim: top=be_sv_generate_iteration_parameter_read
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.6, 27.4: a parameter of a generate block is read from
// another scope by its hierarchical name; in a loop generate each iteration
// has its own, from its genvar value: u.g[1].R == 13 + 1.
// (Vivado xsim 2025.2.1 prints PASS.)
module child;
  if (1) begin : blk
    localparam int P = 7;
  end
  for (genvar i = 0; i < 2; i++) begin : g
    localparam int R = 13 + i;
  end
endmodule

module be_sv_generate_iteration_parameter_read;
  child u();
  int a, c0, c1;
  initial begin
    a = u.blk.P;
    c0 = u.g[0].R;
    c1 = u.g[1].R;
    if (a == 7 && c0 == 13 && c1 == 14) $display("PASS");
    else $display("FAIL %0d %0d %0d", a, c0, c1);
    $finish;
  end
endmodule
