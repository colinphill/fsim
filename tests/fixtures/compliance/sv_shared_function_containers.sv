// fsim: top=sv_shared_function_containers std=2017
// SPDX-License-Identifier: Apache-2.0
// A package class's static function reads its static queue, dynamic array,
// associative array and fixed array: every element, as they are now (IEEE
// 1800-2017 7.5, 7.8, 7.10, 8.9).
package sv_shared_function_containers_pkg;
  class registry;
    int id;
    static registry list[$];
    static registry slots[];
    static registry by_id[int];
    static registry fixed[4];
    static string names[$];
    function new(int i);
      id = i;
      list.push_back(this);
      by_id[i] = this;
      fixed[i - 3] = this;
      names.push_back($sformatf("n%0d", i));
    endfunction
    static function int queued();
      int result;
      for (int i = 0; i < list.size(); i++) result = 10 * result + list[i].id;
      return result;
    endfunction
    static function int second(); return list[1].id; endfunction
    static function bit present(); return list[1] != null; endfunction
    static function int dynamic_total();
      int result;
      foreach (slots[i]) result = 10 * result + slots[i].id;
      return result;
    endfunction
    static function int keyed(int key); return by_id[key].id; endfunction
    static function int fixed_total();
      int result;
      foreach (fixed[i]) if (fixed[i] != null) result = 10 * result + fixed[i].id;
      return result;
    endfunction
    static function string joined();
      string result;
      foreach (names[i]) result = {result, names[i]};
      return result;
    endfunction
  endclass
endpackage

module sv_shared_function_containers;
  import sv_shared_function_containers_pkg::*;
  int failures;
  function automatic void check(string what, int got, int expected);
    if (got != expected) begin
      $display("%s: got %0d, expected %0d", what, got, expected);
      failures++;
    end
  endfunction
  initial begin
    automatic registry a = new(3), b = new(4), c;
    registry::slots = new[2];
    registry::slots[0] = b;
    registry::slots[1] = a;
    check("queue", registry::queued(), 34);
    check("second", registry::second(), 4);
    check("present", registry::present(), 1);
    check("dynamic", registry::dynamic_total(), 43);
    check("associative", registry::keyed(4), 4);
    check("fixed", registry::fixed_total(), 34);
    check("strings", registry::joined() == "n3n4", 1);
    c = new(5);
    registry::list[1] = a;
    registry::slots[0] = c;
    check("queue again", registry::queued(), 335);
    check("second again", registry::second(), 3);
    check("dynamic again", registry::dynamic_total(), 53);
    check("associative again", registry::keyed(5), 5);
    check("fixed again", registry::fixed_total(), 345);
    check("strings again", registry::joined() == "n3n4n5", 1);
    if (failures == 0) $display("PASS");
    else $fatal(1, "%0d failures", failures);
  end
endmodule
