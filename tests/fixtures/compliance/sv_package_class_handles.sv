// fsim: top=sv_package_class_handles std=2017
// SPDX-License-Identifier: Apache-2.0
// A class handle, and an array of class handles, that a package declares: constructed, copied and
// read through an import and through the package's name (IEEE 1800-2017 8.4, 8.7, 8.12, 26.3).
package sv_package_class_handles_pkg;
  class part;
    int count;
    int queue[$];
    string text;
    function new(int value = 1);
      count = value;
    endfunction
    function int get();
      return count;
    endfunction
  endclass
  part one;
  part row[2];
  part list[$];
  part named[string];
endpackage

module sv_package_class_handles;
  import sv_package_class_handles_pkg::*;
  int failures = 0, total;

  function automatic void check(int actual, int expected, string what);
    if (actual != expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  initial begin
    automatic part copy;
    one = new;
    check(one.count, 1, "imported, default");
    one = new(5);
    check(one.get(), 5, "imported, argument");
    sv_package_class_handles_pkg::one = new(6);
    check(sv_package_class_handles_pkg::one.get(), 6, "scoped");
    sv_package_class_handles_pkg::one = sv_package_class_handles_pkg::part::new(7);
    check(sv_package_class_handles_pkg::one.count, 7, "typed constructor");
    one.queue.push_back(8);
    one.queue.push_back(9);
    check(one.queue.size(), 2, "queue member size");
    check(one.queue[1], 9, "queue member element");
    one.text = "text";
    check(one.text.len(), 4, "string member");
    copy = new one;
    one.count = 70;
    check(copy.count, 7, "shallow copy");
    row[1] = new(3);
    check(row[1].count, 3, "array element member");
    check(row[1].get(), 3, "array element method");
    list.push_back(one);
    list.push_back(row[1]);
    check(list[0].count, 70, "queue element member");
    check(list[1].get(), 3, "queue element method");
    named["copy"] = copy;
    check(named["copy"].count, 7, "associative element member");
    foreach (list[i]) total += list[i].count;
    check(total, 73, "foreach");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
