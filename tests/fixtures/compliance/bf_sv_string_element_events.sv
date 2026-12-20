// fsim: top=bf_sv_string_element_events std=2023
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 9.4.2: @(p[i]) and @(s) of a string port connected to one
// element of an array (23.3.3.5) wait for a change of that element's value: a
// change of another element is no event. 9.2.2.2.1: always_comb follows the
// elements it reads.
module bf_sv_string_element_events_in(input string s);
  int n, events = 0;
  always_comb n = s.len();
  always @(s) events++;
endmodule

module bf_sv_string_element_events_out(output string s);
  initial #50 s = "driven";
endmodule

module bf_sv_string_element_events;
  string p[2];
  string q[2];
  int first = 0, second = 0, driven = 0, total, waited = 0;
  bf_sv_string_element_events_in u[0:1](.s(p));
  bf_sv_string_element_events_out x[0:1](.s(q));
  always @(p[0]) first++;
  always @(p[1]) second++;
  always @(q[1]) driven++;
  always_comb total = p[0].len() + 10 * p[1].len();
  initial begin wait (p[1] == "longer"); waited = 1; end

  task automatic check(int a, int b, string what);
    #1;
    if (first != a || second != b || u[0].events != a || u[1].events != b)
      $fatal(1, "%s: events %0d %0d, ports %0d %0d", what, first, second,
        u[0].events, u[1].events);
    if (u[0].n != p[0].len() || u[1].n != p[1].len()
        || total != p[0].len() + 10 * p[1].len())
      $fatal(1, "%s: lengths %0d %0d %0d", what, u[0].n, u[1].n, total);
  endtask

  initial begin
    #1;
    p[0] = "zero"; check(1, 0, "first");
    p[1] = "one"; check(1, 1, "second");
    p[1] = "one"; check(1, 1, "same value");
    p[1] = "longer"; check(1, 2, "second again");
    if (!waited) $fatal(1, "wait on an element");
    p = '{"zero", "bc"}; check(1, 3, "whole array, one element");
    p = '{"a", "b"}; check(2, 4, "whole array");
    #50;
    if (driven != 1 || q[0] != "driven" || q[1] != "driven")
      $fatal(1, "driven elements: %0d [%s] [%s]", driven, q[0], q[1]);
    $display("PASS");
    $finish;
  end
endmodule
