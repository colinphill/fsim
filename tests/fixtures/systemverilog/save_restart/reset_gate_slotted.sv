// SPDX-License-Identifier: Apache-2.0
// $reset after vpi_put_delays on a gate that has a delay slot already
// (IEEE 1800-2023 D.8, 38.32, 28.16). buf #1 g writes through its delay, so
// the plug-in's put (foreign_vpi_save_gate_plugin.c: rise 3 and fall 5 at
// t=10 of the first life) retimes that write in place and splits nothing:
// no plan journal entry records it. The reset's twin takes the delays put on
// the run's drivers as it takes their net delays, so in both lives a rises
// at 20 and y rises at 23 (0 at 22, 1 at 23). A twin without the put would
// rise y at 21 in the second life (y=1 at 22).
//
// life 0 (count 0): the put at t=10 and its readback, y=0 at 22, y=1 at 23.
// life 1 (count 1): the same strobes; the plug-in's put does not run again.
`timescale 1ns/1ns
module top;
  reg a;
  wire y;
  buf #1 g (y, a);
  initial begin
    a = 0;
    #20 a = 1;
    #2 $strobe("#c life=%0d t=%0d y=%b", $reset_count, $time, y);
    #1 $strobe("#c life=%0d t=%0d y=%b", $reset_count, $time, y);
    #30;
    if ($reset_count == 0) $reset(1, 5);
    #5 $finish;
  end
endmodule
