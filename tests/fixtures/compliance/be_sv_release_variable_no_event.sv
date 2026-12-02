// fsim: top=be_sv_release_variable_no_event
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.6.2: a released variable keeps its forced value until the
// next procedural assignment, so releasing it changes no value; an event
// control waits for a value change (9.4.2), so `@(v)` is not resumed by the
// release. (Vivado xsim 2025.2.1 prints PASS.)
module be_sv_release_variable_no_event;
  logic [3:0] v = 4'h3;
  int wakes;
  always @(v) wakes += 1;
  initial begin
    #1 v = 4'h7;
    #1 force v = 4'h9;
    #1 release v;
    #1 v = 4'h1;
    #1;
    if (wakes == 3 && v == 4'h1)
      $display("PASS");
    else
      $display("FAIL wakes=%0d v=%0d", wakes, v);
  end
endmodule
