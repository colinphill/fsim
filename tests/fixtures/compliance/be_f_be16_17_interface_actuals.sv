// fsim: top=be_f_be16_17_interface_actuals std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 23.3.2.4: `.*` connects each port to the same-named object,
// an interface instance or interface port too (found F-BE-16: an interface
// port left unbound). 23.3.3.5: an instance array's interface port connected
// to an interface array of as many elements takes its own element, also for
// a subarray `bb[1]` or a slice `ba[1:2]` (found F-BE-17: subarray refused).
// Values checked on Vivado xsim 2025.2.1.
interface be_f_be16_bus (input logic clk);
  logic [7:0] d;
endinterface
module be_f_be16_leaf (be_f_be16_bus b);
  logic [7:0] v;
  always_comb v = b.d;
endmodule
module be_f_be16_arrb (be_f_be16_bus ba);
  logic [7:0] v;
  always_comb v = ba.d;
endmodule
module be_f_be16_mid (be_f_be16_bus b);
  be_f_be16_leaf l3 (.*);
endmodule
module be_f_be16_17_interface_actuals;
  logic clk = 0;
  be_f_be16_bus b (clk);
  be_f_be16_bus ba [3] (clk);
  be_f_be16_bus bb [2][2] (clk);
  be_f_be16_leaf p3 (.*);
  be_f_be16_mid n1 (.b(b));
  be_f_be16_arrb w [3] (.*);
  be_f_be16_leaf a2 [2] (.b(bb[1]));
  be_f_be16_leaf a3 [2] (.b(ba[1:2]));
  initial begin
    b.d = 5; ba[0].d = 1; ba[1].d = 2; ba[2].d = 3;
    bb[0][0].d = 4; bb[0][1].d = 6; bb[1][0].d = 7; bb[1][1].d = 8;
    #1;
    if (p3.v === 8'd5 && n1.l3.v === 8'd5
        && w[0].v === 8'd1 && w[1].v === 8'd2 && w[2].v === 8'd3
        && a2[0].v === 8'd7 && a2[1].v === 8'd8
        && a3[0].v === 8'd2 && a3[1].v === 8'd3)
      $display("PASS");
    else
      $display("FAIL: %0d %0d %0d %0d %0d %0d %0d %0d %0d", p3.v, n1.l3.v,
        w[0].v, w[1].v, w[2].v, a2[0].v, a2[1].v, a3[0].v, a3[1].v);
    $finish;
  end
endmodule
