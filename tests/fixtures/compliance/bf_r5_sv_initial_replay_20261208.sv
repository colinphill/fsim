// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 6.8, 9.2.1, 27.4: every instance of a generate loop sets
// its variables' declaration initial values and runs its initial
// procedures with its own parameter values and its own variables (each
// instance replays one lowered body: REPLAN R5 S7). Instances with equal
// parameters, instances with different ones, a named initial block and an
// unnamed one, and an initializer that reads a parameter. Expected values
// from Vivado xsim 2025.2.1.
module leaf #(parameter int K = 1) (input logic clk);
  logic [7:0] q = 8'd3;
  logic [7:0] w = 8'(K * 5);
  logic [15:0] r;
  int s;
  initial begin : setup
    r = 16'(K * 100);
  end
  initial s = K + 7;
  always @(posedge clk) q <= q + 8'(K);
endmodule

module top;
  logic clk = 0;
  for (genvar i = 0; i < 4; i++) begin : g
    leaf #(.K(i < 2 ? 2 : i)) l(clk);
  end
  initial begin
    #1;
    if (g[0].l.q != 3 || g[3].l.q != 3 || g[1].l.w != 10 || g[3].l.w != 15
        || g[0].l.r != 200 || g[1].l.r != 200 || g[2].l.r != 200
        || g[3].l.r != 300 || g[0].l.s != 9 || g[3].l.s != 10)
      $display("FAIL init %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
        g[0].l.q, g[3].l.q, g[1].l.w, g[3].l.w, g[0].l.r, g[1].l.r,
        g[2].l.r, g[3].l.r, g[0].l.s, g[3].l.s);
    repeat (2) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    if (g[0].l.q != 7 || g[1].l.q != 7 || g[2].l.q != 7 || g[3].l.q != 9)
      $display("FAIL q %0d %0d %0d %0d", g[0].l.q, g[1].l.q, g[2].l.q,
        g[3].l.q);
    else
      $display("PASS");
    $finish;
  end
endmodule
