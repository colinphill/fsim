// fsim: top=sv_covergroup_automatic_bins
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 19.5.3: a coverpoint that declares no bins has automatic
// bins over its values, N = min(2^M, auto_bin_max), the first N-1 taking
// floor(2^M/N) consecutive values each and the last the rest; one per named
// value of an enumeration. Ignore and illegal bins only take their values
// out of the automatic bins (19.5.5, 19.5.6). A coverpoint its iff never
// admits still has its bins, uncovered. A cross of automatic coverpoints
// has the cross of their bins (19.6). Coverage is the share of bins covered
// (19.11). Every expected value was checked on Vivado xsim 2025.2.1.
//   g1 2-bit, 0 and 1 sampled: 2/4 = 50
//   g2 8-bit, 0..3 sampled: one of 64 bins of 4 values = 1.5625
//   g3 enumeration of 3, one sampled: 33.33
//   g4 signed 3-bit, -4 and 3 sampled: 2/8 = 25
//   g5 auto_bin_max 3 on 2-bit: {0} {1} {2,3}, 3 sampled: 33.33
//   g6 ignore_bins {0}: bins {1} {2} {3}, 1 sampled: 33.33
//   g10 illegal_bins {3}: bins {0} {1} {2}, 1 sampled: 33.33
//   g7 pa 2-bit, 2 sampled: 25; pf never admitted: 0 of 2; group 12.5
//   g8 pa 25, pf 50, cross 1 of 8 = 12.5; group 29.17
//   g9 never sampled: 0
module sv_covergroup_automatic_bins;
  typedef enum {RED, GREEN, BLUE} color_t;
  bit [1:0] a; bit [7:0] b; color_t c; bit signed [2:0] s; bit [1:0] d;
  bit [1:0] e; bit f; bit en;
  covergroup g1; coverpoint a; endgroup
  covergroup g2; coverpoint b; endgroup
  covergroup g3; coverpoint c; endgroup
  covergroup g4; coverpoint s; endgroup
  covergroup g5; option.auto_bin_max = 3; coverpoint d; endgroup
  covergroup g6; coverpoint e { ignore_bins i = {0}; } endgroup
  covergroup g7; pa: coverpoint a; pf: coverpoint f iff (en); endgroup
  covergroup g8; pa: coverpoint a; pf: coverpoint f; x: cross pa, pf; endgroup
  covergroup g9; coverpoint a; endgroup
  covergroup g10; coverpoint e { illegal_bins i = {3}; } endgroup
  g1 c1 = new; g2 c2 = new; g3 c3 = new; g4 c4 = new; g5 c5 = new;
  g6 c6 = new; g7 c7 = new; g8 c8 = new; g9 c9 = new; g10 c10 = new;
  int failures;
  task automatic check(string name, real got, real expected);
    if (got < expected - 0.001 || got > expected + 0.001) begin
      $display("FAIL %s = %f, expected %f", name, got, expected);
      failures++;
    end
  endtask
  initial begin
    a = 0; c1.sample(); a = 1; c1.sample();
    for (int i = 0; i < 4; i++) begin b = i; c2.sample(); end
    c = GREEN; c3.sample();
    s = -4; c4.sample(); s = 3; c4.sample();
    d = 3; c5.sample();
    e = 1; c6.sample(); e = 0; c6.sample();
    en = 0; a = 2; c7.sample();
    a = 1; f = 1; c8.sample();
    e = 1; c10.sample();
    check("g1", c1.get_inst_coverage(), 50.0);
    check("g2", c2.get_inst_coverage(), 1.5625);
    check("g3", c3.get_inst_coverage(), 100.0 / 3.0);
    check("g4", c4.get_inst_coverage(), 25.0);
    check("g5", c5.get_inst_coverage(), 100.0 / 3.0);
    check("g6", c6.get_inst_coverage(), 100.0 / 3.0);
    check("g7", c7.get_inst_coverage(), 12.5);
    check("g7.pa", c7.pa.get_inst_coverage(), 25.0);
    check("g7.pf", c7.pf.get_inst_coverage(), 0.0);
    check("g8", c8.get_inst_coverage(), 87.5 / 3.0);
    check("g8.x", c8.x.get_inst_coverage(), 12.5);
    check("g9", c9.get_inst_coverage(), 0.0);
    check("g10", c10.get_inst_coverage(), 100.0 / 3.0);
    if (failures == 0)
      $display("PASS");
  end
endmodule
