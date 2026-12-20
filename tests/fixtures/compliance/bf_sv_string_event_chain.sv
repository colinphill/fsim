// fsim: top=bf_sv_string_event_chain std=2023
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 4.3, 9.4.2: a change of a string is an event of the time step
// that makes it, also when the process that stores it was itself woken by a
// string's event, or ran at time 0. The same holds for an array of strings.
module bf_sv_string_event_chain;
  string s, x, y, c;
  string sa[2], sb[2];
  logic a = 0;
  int errors = 0, seen_x = 0, seen_y = 0, seen_c = 0, seen_sb = 0;
  realtime at_x = -1, at_y = -1, at_c = -1, at_sb = -1;

  always @(s) x = {s, "+"};
  always @(x) begin seen_x++; at_x = $realtime; end
  always_comb y = {x, "!"};
  always @(y) begin seen_y++; at_y = $realtime; end
  always_comb c = a ? "one" : "zero";
  always @(c) begin seen_c++; at_c = $realtime; end
  always @(sa) sb[1] = {sa[0], "-"};
  always @(sb) begin seen_sb++; at_sb = $realtime; end

  task check(string what, realtime got, realtime want);
    if (got != want) begin
      $display("FAIL: %s at %0t, expected %0t", what, got, want);
      errors++;
    end
  endtask

  initial begin
    #5 s = "a";
    #2;
    check("x", at_x, 5);
    check("y", at_y, 5);
    #3 sa[0] = "b";
    #2;
    check("sb", at_sb, 10);
    #3 a = 1;
    #2;
    check("c", at_c, 15);
    #3 s = "last";
  end

  // Nothing else happens after the last change: its events must not be lost.
  final begin
    check("last x", at_x, 20);
    check("last y", at_y, 20);
    if (seen_x != 2 || seen_c < 1 || seen_sb != 1 || x != "last+" || y != "last+!" || sb[1] != "b-") begin
      $display("FAIL: %0d %0d %0d %0d %s %s %s", seen_x, seen_y, seen_c, seen_sb, x, y, sb[1]);
      errors++;
    end
    if (errors == 0) $display("PASS");
  end
endmodule
