// SPDX-License-Identifier: Apache-2.0
// Lowered-body cache fixture (REPLAN R8): SystemVerilog package functions.
package calc_sv_pkg;
  localparam int K = 3;
  function automatic int scale(int x);
    return x * K * dep_sv_pkg::M;
  endfunction
  function automatic int accumulate(int total, int x);
    return total + scale(x);
  endfunction
endpackage

module tb_sv;
  import calc_sv_pkg::*;
  initial begin
    int total;
    total = 0;
    for (int i = 1; i <= 4; i++) total = accumulate(total, i);
    $display("RESULT total=%0d", total);
  end
endmodule
