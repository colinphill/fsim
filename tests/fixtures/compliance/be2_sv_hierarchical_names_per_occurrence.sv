// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.6, 23.8, 27.6: hierarchical names resolve through the
// instance and generate block tree. Each instance, each element of an array
// of instances and each loop generate iteration has its own objects.
module leaf #(parameter int ID = 0) ();
  logic [7:0] v;
  initial v = 8'(ID);
  // Upward: `mid.w` names the enclosing instance's object (23.8).
  logic [7:0] up;
  always @* up = mid.w;
endmodule

module mid #(parameter int BASE = 0) ();
  logic [7:0] w;
  initial w = 8'(BASE + 100);
  leaf #(.ID(BASE + 1)) a ();
  leaf #(.ID(BASE + 2)) arr [0:1] ();
  for (genvar i = 0; i < 2; i++) begin : g
    logic [7:0] e;
    initial e = 8'(BASE + 10 + i);
    if (i == 1) begin : inner
      logic [7:0] deep;
      initial deep = 8'(BASE + 50);
    end
  end
endmodule

module top;
  mid #(.BASE(0)) m0 ();
  mid #(.BASE(200)) m1 ();
  initial begin
    #1;
    if (m0.a.v === 8'd1 && m1.a.v === 8'd201
        && m0.arr[0].v === 8'd2 && m0.arr[1].v === 8'd2
        && m1.arr[1].v === 8'd202
        && m0.g[0].e === 8'd10 && m0.g[1].e === 8'd11
        && m1.g[0].e === 8'd210 && m1.g[1].e === 8'd211
        && m0.g[1].inner.deep === 8'd50 && m1.g[1].inner.deep === 8'd250
        && $root.top.m1.w === 8'd300 && top.m0.w === 8'd100
        && m0.a.up === 8'd100 && m1.arr[0].up === 8'd44)
      $display("PASS");
    else
      $display("FAIL: %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
        m0.a.v, m1.a.v, m0.arr[0].v, m1.arr[1].v, m0.g[0].e, m1.g[1].e,
        m0.g[1].inner.deep, m1.g[1].inner.deep, $root.top.m1.w, top.m0.w,
        m0.a.up, m1.arr[0].up);
  end
endmodule
