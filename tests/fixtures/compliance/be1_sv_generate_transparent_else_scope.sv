// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// A nested generate under an unnamed else (transparent, IEEE 1800-2023
// 27.5) inside a named block sees the named block's declarations (27.6).
module top;
  localparam int P = 1;
  if (P == 1) begin : a
    wire [7:0] w = 8'h5a;
    if (P == 0) begin : b
      initial $display("FAIL: wrong branch");
    end else if (P == 1) begin : c
      wire [7:0] v = w;
      initial #1 begin
        if (v === 8'h5a) $display("PASS");
        else $display("FAIL: v=%h", v);
      end
    end
  end
endmodule
