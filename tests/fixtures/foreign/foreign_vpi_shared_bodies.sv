// SPDX-License-Identifier: Apache-2.0
// VPI over module instances whose processes share one body (REPLAN R5 S6):
// each instance's processes (vpiProcess from the instance) have statements
// that name that instance's objects (IEEE 1800-2023 37.10, 37.13), a
// value change callback on one instance's variable sees that variable only
// (38.36.1), and each instance's variables read their own values (38.15).
// g[i] instances share every body (equal parameters); h[i] instances differ
// only in the value of K. acc of an instance with d = i + 1 after three rising
// edges is 3 * (i + 1 + K): g[i]: 6, 9, 12, 15; h[i], K = i: 3, 9, 15, 21.
`timescale 1ns/1ps
module sb_leaf #(parameter int K = 1) (input logic clk, input logic [7:0] d,
  output logic [7:0] q);
  logic [7:0] acc = 8'd0;
  int events = 0;
  always @(posedge clk) acc <= acc + d + 8'(K);
  always @(acc) events <= events + 1;
  always @(acc) q = acc;
endmodule

module top;
  logic clk = 1'b0;
  logic [7:0] d [0:3] = '{8'd1, 8'd2, 8'd3, 8'd4};
  for (genvar i = 0; i < 4; i++) begin : g
    sb_leaf #(.K(1)) u(.clk(clk), .d(d[i]), .q());
  end
  for (genvar i = 0; i < 4; i++) begin : h
    sb_leaf #(.K(i)) u(.clk(clk), .d(d[i]), .q());
  end
  initial begin
    repeat (3) begin
      #5 clk = 1'b1;
      #5 clk = 1'b0;
    end
  end
endmodule
