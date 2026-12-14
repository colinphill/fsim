// fsim: top=sv_covergroup_automatic_bins_edges
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 19.5.3, 19.5.5, 19.6.1.1, 19.7: automatic bins at the edges.
// The bins divide every value of the type; ignored and illegal values are
// then taken out of them and a bin left with none is not made. Every
// expected value was checked on Vivado xsim 2025.2.1.
//   h2 64-bit unsigned, 0, 2^63 and 2^64-1 sampled: 3 of 64 = 4.6875
//   h3 ignore {7,8} and a transition ignore bin, 0 and 200 sampled: 2 of 64
//   m1 wildcard ignore 4'b1??? (8..15): bins 0..7, 0, 3, 7 sampled: 37.5
//   m2 8-bit, [0:127] ignored: 64 bins of 4, 32 left; 128 sampled: 3.125
//   m5 2-bit, ignore {4} (no such value): 4 bins, 0 sampled: 25
//   m3 int formal of `with function sample`: 64 bins; 5 and -5: 3.125
//   h1 64 x 64 x 64 cross, two tuples sampled: 2 of 262144; group 2.3439
//   x1 bins {1,2,3} and {10}, cross bin binsof(ca) intersect {1}: a sample of
//      3 is in the selected bin: 1 of 2 = 50
//   x2 automatic [4:7], binsof(ca) intersect {5}, 6 sampled: 1 of 64
//   l1 coverpoint auto_bin_max 4 on 8 bits, 0 and 200 sampled: 50
module sv_covergroup_automatic_bins_edges;
  bit [63:0] a64; bit [7:0] t; bit [3:0] w; bit [7:0] g; bit [1:0] o;
  bit [7:0] p, q, r; bit [7:0] xa, xb; bit [7:0] v;
  covergroup ch2; coverpoint a64; endgroup
  covergroup ch3; coverpoint t { ignore_bins v = {7,8}; ignore_bins tr = (1=>3=>5); } endgroup
  covergroup cm1; coverpoint w { wildcard ignore_bins i = {4'b1???}; } endgroup
  covergroup cm2; coverpoint g { ignore_bins i = {[0:127]}; } endgroup
  covergroup cm5; coverpoint o { ignore_bins i = {4}; } endgroup
  covergroup cm3 with function sample(int x); coverpoint x; endgroup
  covergroup ch1; cp : coverpoint p; cq : coverpoint q; cr : coverpoint r; x : cross cp, cq, cr; endgroup
  covergroup cx1; ca : coverpoint xa { bins lo = {1,2,3}; bins hi = {10}; } cb : coverpoint xb { bins one = {0}; }
    x : cross ca, cb { bins sel = binsof(ca) intersect {1}; } endgroup
  covergroup cx2; ca : coverpoint xa; cb : coverpoint xb { bins one = {0}; }
    x : cross ca, cb { bins sel = binsof(ca) intersect {5}; } endgroup
  covergroup cl1; cp : coverpoint v { option.auto_bin_max = 4; } endgroup
  ch2 h2 = new; ch3 h3 = new; cm1 m1 = new; cm2 m2 = new; cm5 m5 = new; cm3 m3 = new;
  ch1 h1 = new; cx1 x1 = new; cx2 x2 = new; cl1 l1 = new;
  int failures;
  task automatic check(string name, real got, real expected);
    if (got < expected - 0.0001 || got > expected + 0.0001) begin
      $display("FAIL %s = %f, expected %f", name, got, expected);
      failures++;
    end
  endtask
  initial begin
    a64 = 64'hFFFF_FFFF_FFFF_FFFF; h2.sample(); a64 = 64'h8000_0000_0000_0000; h2.sample(); a64 = 0; h2.sample();
    t = 0; h3.sample(); t = 200; h3.sample();
    w = 0; m1.sample(); w = 3; m1.sample(); w = 7; m1.sample();
    g = 128; m2.sample();
    o = 0; m5.sample();
    m3.sample(5); m3.sample(-5);
    p = 1; q = 2; r = 3; h1.sample(); p = 200; q = 100; r = 50; h1.sample();
    xa = 3; xb = 0; x1.sample();
    xa = 6; xb = 0; x2.sample();
    v = 0; l1.sample(); v = 200; l1.sample();
    check("h2", h2.get_inst_coverage(), 4.6875);
    check("h3", h3.get_inst_coverage(), 3.125);
    check("m1", m1.get_inst_coverage(), 37.5);
    check("m2", m2.get_inst_coverage(), 3.125);
    check("m5", m5.get_inst_coverage(), 25.0);
    check("m3", m3.get_inst_coverage(), 3.125);
    check("h1.x", h1.x.get_inst_coverage(), 200.0 / 262144.0);
    check("h1", h1.get_inst_coverage(), (3.125 * 3.0 + 200.0 / 262144.0) / 4.0);
    check("x1.x", x1.x.get_inst_coverage(), 50.0);
    check("x2.x", x2.x.get_inst_coverage(), 100.0 / 64.0);
    check("l1", l1.get_inst_coverage(), 50.0);
    if (failures == 0)
      $display("PASS");
  end
endmodule
