// SPDX-License-Identifier: Apache-2.0
// fsim: top=sv_nested_element_patterns std=2017
// An assignment pattern written to an element of a nested container: of a
// variable, an automatic variable or a class property (IEEE 1800-2017 7.2.2,
// 7.4.5, 7.8, 10.9.2).
module sv_nested_element_patterns;
  typedef struct {
    int state;
    bit ret;
    string text;
  } info_t;

  class key;
  endclass

  class store;
    info_t by_key[key][key][int];
    info_t fixed[2][int];

    function bit visit(key l, key r, int p);
      info_t old;
      if (!by_key.exists(l) || !by_key[l].exists(r) || !by_key[l][r].exists(p)) begin
        by_key[l][r][p] = '{1, 0, "started"};
        return 0;
      end
      old = by_key[l][r][p];
      by_key[l][r][p] = '{state: old.state + 1, ret: 1, text: "finished"};
      return by_key[l][r][p].state == 2 && by_key[l][r][p].ret
        && by_key[l][r][p].text == "finished" && old.text == "started";
    endfunction
  endclass

  info_t module_map[int][int];
  info_t module_array[2][3];

  initial begin
    automatic info_t map[string][int];
    automatic store s = new;
    automatic key a = new, b = new;
    automatic bit ok = 1;
    if (s.visit(a, b, 1) || !s.visit(a, b, 1) || s.visit(b, a, 1) || s.by_key.size() != 2) begin
      $display("FAIL property");
      ok = 0;
    end
    s.fixed[1][5] = '{default: 0, text: "x"};
    map["k"][4] = '{6, 0, "y"};
    module_map[1][2] = '{5, 1, "z"};
    module_map[1][3] <= '{9, 1, "nb"};
    module_array[1][2] = '{7, 1, "w"};
    #1;
    if (s.fixed[1][5].text != "x" || s.fixed[0].size() != 0 || map["k"][4].state != 6
        || map["k"][4].text != "y" || module_map[1][2].text != "z"
        || module_map[1][3].state != 9 || module_array[1][2].text != "w"
        || module_array[0][2].state != 0) begin
      $display("FAIL elements");
      ok = 0;
    end
    if (ok)
      $display("PASS");
  end
endmodule
