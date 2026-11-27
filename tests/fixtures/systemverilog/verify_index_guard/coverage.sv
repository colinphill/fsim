// SPDX-License-Identifier: Apache-2.0
// A covergroup instance that is sampled, for the coverage-maps owner guard of
// verify mode (FSIM_VERIFY_LOOKUP_CORRUPT=sim-coverage-maps).
module top;
  bit clk;
  int v;
  covergroup cg @(posedge clk);
    coverpoint v { bins lo = {[0:3]}; bins hi = {[4:7]}; }
  endgroup
  cg c = new;
  initial begin
    repeat (4) begin
      v = $urandom_range(7);
      #1 clk = 1;
      #1 clk = 0;
    end
    $display("done");
  end
endmodule
