// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.11: a bind directive instantiates a checker module in
// every instance of its target. The active bind stack of the elaboration
// holds the directive while the target's unit is elaborated.
module VerifyBindChild(input logic a);
endmodule

module VerifyBindMonitor(input logic a);
endmodule

bind VerifyBindChild VerifyBindMonitor mon(.a(a));

module VerifyBindTop;
  logic s;
  VerifyBindChild c(.a(s));
  initial begin
    s = 1'b1;
    #1;
    $display("PASS");
  end
endmodule
