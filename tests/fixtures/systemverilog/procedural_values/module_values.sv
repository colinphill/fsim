// SPDX-License-Identifier: Apache-2.0
// Values in module processes and automatic tasks: $cast to an enumeration
// takes the source's own value, so a value that names a member only after
// truncation is no member and the destination keeps its value (IEEE
// 1800-2023 6.24.2); a block-local real or integral variable's initializer
// converts as an assignment does, rounding away from zero (6.8, 6.12.2);
// the sampled value of an automatic variable, and a past value of one, is
// its current value, so it never changes, rises or falls (16.5.1, 16.9.3).
typedef enum logic [1:0] {RED, GREEN, BLUE} color_t;
// Every instance writes its own variable through a run-time index (23.3.2).
module index_write(input logic clk, input logic [1:0] at, output logic [3:0] q, output logic [3:0] decoded);
  always @(posedge clk) q[at] <= 1'b1;
  always_comb begin
    decoded = 0;
    decoded[at] = 1;
  end
endmodule
// A change made and undone in one activation is two events (9.4.2).
module undone_edges;
  logic a = 1, b = 0, go = 0, clk = 0;
  logic [3:0] q0, q1, d0, d1;
  int rises = 0, falls = 0, waits = 0, own = 0;
  index_write i0(clk, 2'd0, q0, d0);
  index_write i1(clk, 2'd1, q1, d1);
  always @(posedge a) own++;
  always @(posedge b) rises++;
  always @(negedge b) falls++;
  always @(posedge go) begin
    b = 1;
    b = 0;
  end
  initial begin
    @(posedge b);
    waits = 1;
  end
  initial begin
    #5 a = 0;
    a = 1;
    b = 1;
    b = 0;
    #1;
    if (own != 1 || rises != 1 || falls != 1 || waits != 1)
      $fatal(1, "a change undone in one activation ran %0d %0d %0d %0d processes", own, rises, falls, waits);
    go = 1;
    #1;
    if (rises != 2 || falls != 2)
      $fatal(1, "a change undone in an edge process ran %0d %0d processes", rises, falls);
    clk = 1;
    #1;
    if (q0 !== 4'bxxx1 || q1 !== 4'bxx1x || d0 !== 4'b0001 || d1 !== 4'b0010)
      $fatal(1, "two instances wrote through their indexes %b %b %b %b", q0, q1, d0, d1);
  end
endmodule
module top;
  undone_edges edges();
  color_t color = BLUE;
  int k;
  task automatic locals();
    real lr = 3;
    int li = 7.6;
    shortint ls = -2.5;
    begin
      real br = 5;
      int bi = -7.5;
      $display("task %f %0d %0d %f %0d", lr, li, ls, br, bi);
    end
  endtask
  task automatic samples(input int a);
    int n = a + 1;
    $display("sampled %0d %0d %0d", $sampled(n), $sampled(n * 2 + a), $past(n));
    $display("changes %b %b %b %b", $stable(n), $changed(n), $rose(n[0]), $fell(n[0]));
  endtask
  initial begin
    k = $cast(color, 6);
    $display("cast %0d %s", k, color.name());
    k = $cast(color, 1);
    $display("cast %0d %s", k, color.name());
    k = $cast(color, -2);
    $display("cast %0d %s", k, color.name());
    begin
      static real ir = 2;
      static int ii = 2.5;
      $display("block %f %0d", ir, ii);
    end
    locals();
    samples(4);
  end
endmodule
