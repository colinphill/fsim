// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 21.2.1, 21.2.1.6, 9.2: processes that display text and
// values (and one that displays its own scope with %m) behave the same in
// every instance of a generate loop (each instance replays one lowered body
// when its lowering names no instance: REPLAN R5 S7). Instances with equal
// parameters and with different ones. Expected values from Vivado xsim
// 2025.2.1.
module dr_leaf #(parameter int K = 1) (input logic clk);
  logic [7:0] q = 8'd0;
  int shown = 0;
  initial $display("dr_leaf K=%0d", K);
  always @(posedge clk) begin
    q <= q + 8'(K);
    if (q > 8'd250) $display("dr_leaf wrap %0d at %0t", q, $time);
    shown <= shown + 1;
  end
  always @(posedge clk) if (q == 8'd200) $display("%m reached %0d", q);
endmodule

module top;
  logic clk = 0;
  for (genvar i = 0; i < 4; i++) begin : g
    dr_leaf #(.K(i < 2 ? 2 : i)) l(clk);
  end
  initial begin
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    if (g[0].l.q != 6 || g[1].l.q != 6 || g[2].l.q != 6 || g[3].l.q != 9
        || g[0].l.shown != 3 || g[3].l.shown != 3)
      $display("FAIL %0d %0d %0d %0d %0d %0d", g[0].l.q, g[1].l.q, g[2].l.q,
        g[3].l.q, g[0].l.shown, g[3].l.shown);
    else
      $display("PASS");
    $finish;
  end
endmodule
