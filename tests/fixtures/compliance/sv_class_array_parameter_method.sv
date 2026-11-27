// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.20.2: an unpacked array value parameter of a class
// holds its actual's elements in each specialization; a method indexes it
// with a constant index.
module top;
  class A #(int VALS[3] = '{1, 2, 3});
    function int last();
      return VALS[2];
    endfunction
  endclass

  int failures;

  initial begin
    static A #('{4, 5, 6}) a = new;
    static A d = new;
    if (a.last() != 6)
      failures++;
    if (d.last() != 3)
      failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
