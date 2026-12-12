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
  // A time of 5 in the caller's time unit, formatted: the format takes the
  // unit of the code that lowers it, the caller's (audit C1, tb_time.sv).
  function automatic string stamp();
    return $sformatf("%0t", 5);
  endfunction
  // A named block: whether it keeps its markers follows the design's
  // disable labels (audit C3, disabler.sv).
  function automatic int with_block(int x);
    begin : blk
      return x + 1;
    end
  endfunction
endpackage

module tb_sv;
  import calc_sv_pkg::*;
  initial begin
    int total;
    total = 0;
    for (int i = 1; i <= 4; i++) total = accumulate(total, i);
    total = with_block(total) - 1;
    $display("RESULT total=%0d", total);
  end
endmodule
