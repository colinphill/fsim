// SPDX-License-Identifier: Apache-2.0
// fsim: top=sv_static_container_foreach std=2017
// foreach over a static array, queue or associative array property, named
// in the class, by its scope or through a type parameter (IEEE 1800-2017
// 8.9, 12.7.3).
package sv_static_container_foreach_pkg;
  class registry;
    static registry list[$];
    static int by_name[string];
    static bit [3:0] table_[2][3];
    int id;

    function new(int i);
      id = i;
      list.push_back(this);
      by_name[$sformatf("n%0d", i)] = i;
    endfunction

    extern static function int total();

    function int instance_total();
      int result;
      foreach (list[i]) result += list[i].id;
      return result;
    endfunction
  endclass

  function int registry::total();
    int result;
    foreach (list[i]) result += list[i].id;
    foreach (by_name[name]) result += 100 * by_name[name];
    foreach (table_[i, j]) result += 10000 * table_[i][j];
    return result;
  endfunction
endpackage

module sv_static_container_foreach;
  import sv_static_container_foreach_pkg::*;

  class holder #(type T = registry);
    static T items[$];
    static function int count();
      int result;
      foreach (items[i]) result += i + 1;
      return result;
    endfunction
  endclass

  initial begin
    automatic registry a = new(3), b = new(4);
    automatic int outside = 0;
    registry::table_[1][2] = 1;
    holder#(registry)::items = '{a, b, a};
    foreach (registry::list[i]) outside += registry::list[i].id;
    if (registry::total() == 10707 && a.instance_total() == 7 && outside == 7
        && holder#(registry)::count() == 6 && holder#(int)::count() == 0)
      $display("PASS");
    else
      $display("FAIL %0d %0d %0d %0d %0d", registry::total(), a.instance_total(), outside,
        holder#(registry)::count(), holder#(int)::count());
  end
endmodule
