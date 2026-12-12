// SPDX-License-Identifier: Apache-2.0
// Lowered-body cache fixture (REPLAN R8, audit C3): a second top that
// disables a block of its own named like calc_sv_pkg::with_block's. The
// design's disable labels decide whether a named block keeps its markers,
// so tb_sv's bodies filled without this unit are not replayed with it.
module disabler;
  initial begin : blk
    #1;
  end
  initial disable blk;
endmodule
