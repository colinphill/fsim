// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 25.3, 25.5, 9.2.2, 27.4: each instance of a generate loop
// reads, waits on and writes the members of the interface instance its
// interface port connects, never another instance's (each instance replays
// one lowered body: REPLAN R5 S7). Instances with equal parameters and with
// different ones; a modport port; an event control, a read and a
// nonblocking write through the port; an initial procedure reading through
// it; a port without a modport whose process also names one instance's
// interface by an absolute name (a member read and a function call, 23.6):
// those stay that instance's in every instance, while the same members
// through the port are each instance's own. Expected values from Vivado
// xsim 2025.2.1.
interface rp_if(input logic clk);
  logic [7:0] d;
  logic [7:0] q;
  logic [7:0] seen;
  logic [7:0] q2;
  logic [7:0] q3;
  logic [7:0] q4;
  function automatic logic [7:0] dval();
    return d;
  endfunction
  modport user(input clk, input d, output q, output seen);
endinterface

module rp_leaf #(parameter int K = 1) (rp_if.user b);
  initial b.seen = 8'(K + 40);
  always @(posedge b.clk) b.q <= b.d + 8'(K);
endmodule

module rp_abs (rp_if b);
  always @(posedge b.clk) b.q2 <= top.g[0].bi.d;
endmodule

module rp_port_call (rp_if b);
  always @(posedge b.clk) b.q4 <= b.dval();
endmodule

module rp_abs_call (rp_if b);
  always @(posedge b.clk) b.q3 <= top.g[0].bi.dval();
endmodule

module top;
  logic clk = 0;
  for (genvar i = 0; i < 4; i++) begin : g
    rp_if bi(clk);
    rp_leaf #(.K(i < 2 ? 3 : i)) l(bi);
    rp_abs a(bi);
    rp_abs_call c(bi);
    rp_port_call pc(bi);
  end
  initial begin
    g[0].bi.d = 8'd10;
    g[1].bi.d = 8'd20;
    g[2].bi.d = 8'd30;
    g[3].bi.d = 8'd40;
    #1;
    if (g[0].bi.seen != 43 || g[1].bi.seen != 43 || g[2].bi.seen != 42
        || g[3].bi.seen != 43)
      $display("FAIL seen %0d %0d %0d %0d", g[0].bi.seen, g[1].bi.seen,
        g[2].bi.seen, g[3].bi.seen);
    #4 clk = 1;
    #5 clk = 0;
    if (g[0].bi.q != 13 || g[1].bi.q != 23 || g[2].bi.q != 32
        || g[3].bi.q != 43)
      $display("FAIL q %0d %0d %0d %0d", g[0].bi.q, g[1].bi.q, g[2].bi.q,
        g[3].bi.q);
    else if (g[1].bi.q2 != 10 || g[3].bi.q2 != 10 || g[1].bi.q3 != 10
        || g[3].bi.q3 != 10 || g[0].bi.q4 != 10 || g[1].bi.q4 != 20
        || g[3].bi.q4 != 40)
      $display("FAIL abs %0d %0d %0d %0d %0d %0d %0d", g[1].bi.q2,
        g[3].bi.q2, g[1].bi.q3, g[3].bi.q3, g[0].bi.q4, g[1].bi.q4,
        g[3].bi.q4);
    else
      $display("PASS");
    $finish;
  end
endmodule
