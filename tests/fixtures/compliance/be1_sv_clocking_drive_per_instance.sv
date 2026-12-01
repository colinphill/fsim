// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 14.3, 14.16, 23.3.2, 27.4: each instance (including array
// elements and loop-generate iterations) has its own clocking block, whose
// inout clockvar drives write that instance's signal only.
module drv #(parameter int V = 0) (input logic clk, output logic [7:0] bus);
  clocking cb @(posedge clk);
    inout bus;
  endclocking
  initial begin
    @(cb);
    cb.bus <= 8'(V);
    @(cb);
    @(cb);
  end
endmodule

module top;
  logic clk = 0;
  always #5 clk = ~clk;
  wire [7:0] b0, b1;
  wire [7:0] ba [2];
  wire [7:0] bg [2];
  drv #(.V(11)) u0 (.clk(clk), .bus(b0));
  drv #(.V(22)) u1 (.clk(clk), .bus(b1));
  drv #(.V(33)) ua [1:0] (.clk(clk), .bus({ba[1], ba[0]}));
  for (genvar i = 0; i < 2; i++) begin : g
    drv #(.V(40 + i)) ug (.clk(clk), .bus(bg[i]));
  end
  initial begin
    #40;
    if (b0 === 8'd11 && b1 === 8'd22 && ba[0] === 8'd33 && ba[1] === 8'd33
        && bg[0] === 8'd40 && bg[1] === 8'd41)
      $display("PASS");
    else
      $display("FAIL: %0d %0d %0d %0d %0d %0d", b0, b1, ba[0], ba[1],
        bg[0], bg[1]);
    $finish;
  end
endmodule
