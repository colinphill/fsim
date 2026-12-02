// fsim: top=be_sv_alias_generate_outer
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.11, 23.9: an alias in a generate block may name nets of
// the enclosing module; they become the same net as the block's own. The
// generate block's `x` is joined with the module's `b`, itself joined with
// `a`, which is the concatenation {c, d}. (Vivado xsim 2025.2.1 prints PASS.)
module be_sv_alias_generate_outer;
  wire [3:0] a, b;
  wire [1:0] c, d;
  alias a = {c, d};
  alias b = a;
  generate
    if (1) begin : g
      wire [3:0] x;
      alias x = b;
    end
  endgenerate
  assign c = 2'b10;
  assign d = 2'b01;
  initial begin
    #1;
    if (a === 4'b1001 && b === 4'b1001 && g.x === 4'b1001)
      $display("PASS");
    else
      $display("FAIL a=%b b=%b x=%b", a, b, g.x);
  end
endmodule
