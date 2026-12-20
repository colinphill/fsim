// fsim: top=bf_sv_string_element_port_actuals std=2023
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.3.3.2, 23.3.3.5, 7.4.5: a string port connected to one
// element of an array of strings is that element, in an array of any
// direction and number of dimensions; an instance array connected to a row
// takes one element of it per instance, leftmost first.
module bf_sv_string_element_port_actuals_in(input string s, output int n);
  always_comb n = s.len();
endmodule

module bf_sv_string_element_port_actuals_out #(parameter string TEXT = "")
    (output string s);
  initial #1 s = TEXT;
endmodule

module bf_sv_string_element_port_actuals_ref(ref string s);
  initial #2 s = {s, "+"};
endmodule

module bf_sv_string_element_port_actuals;
  parameter int K = 2;
  string up[3], down[3:1], m[2][3], r[2];
  int n_up, n_down, n_m, n_row[3], n_gen[3];
  bf_sv_string_element_port_actuals_in a(.s(up[1]), .n(n_up));
  bf_sv_string_element_port_actuals_in b(.s(down[K + 1]), .n(n_down));
  bf_sv_string_element_port_actuals_in c(.s(m[1][2]), .n(n_m));
  bf_sv_string_element_port_actuals_in row[0:2](.s(m[0]), .n(n_row));
  for (genvar g = 0; g < 3; g++) begin : gen
    bf_sv_string_element_port_actuals_in e(.s(up[g]), .n(n_gen[g]));
  end
  bf_sv_string_element_port_actuals_out #("driven") o(.s(m[1][0]));
  bf_sv_string_element_port_actuals_ref f(.s(r[1]));

  initial begin
    up = '{"a", "bb", "ccc"};
    down[3] = "three"; down[1] = "x";
    m[0][0] = "1"; m[0][1] = "22"; m[0][2] = "333";
    m[1][1] = "untouched"; m[1][2] = "4444";
    r = '{"left", "right"};
    #1;
    if (n_up != 2 || n_down != 5 || n_m != 4) $fatal(1, "one: %0d %0d %0d", n_up, n_down, n_m);
    if (n_row[0] != 1 || n_row[1] != 2 || n_row[2] != 3)
      $fatal(1, "row: %0d %0d %0d", n_row[0], n_row[1], n_row[2]);
    if (n_gen[0] != 1 || n_gen[1] != 2 || n_gen[2] != 3)
      $fatal(1, "generate: %0d %0d %0d", n_gen[0], n_gen[1], n_gen[2]);
    up[1] = "changed"; down[3] = "";
    #2;
    if (n_up != 7 || n_gen[1] != 7 || n_down != 0) $fatal(1, "change: %0d %0d %0d", n_up, n_gen[1], n_down);
    if (m[1][0] != "driven" || m[1][1] != "untouched") $fatal(1, "output: [%s] [%s]", m[1][0], m[1][1]);
    if (r[1] != "right+" || r[0] != "left") $fatal(1, "ref: [%s] [%s]", r[0], r[1]);
    $display("PASS");
    $finish;
  end
endmodule
