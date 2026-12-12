// SPDX-License-Identifier: Apache-2.0
// Lowered-body cache fixture (REPLAN R8, audit C1): a caller whose time
// unit the package function's time format takes. Recompiled with another
// timescale (and nothing else changed), what it filled is not replayed.
`timescale 1ns/1ps
module tb_time;
  import calc_sv_pkg::*;
  initial begin
    #3;
    $display("RESULT stamp=%s", stamp());
  end
endmodule
