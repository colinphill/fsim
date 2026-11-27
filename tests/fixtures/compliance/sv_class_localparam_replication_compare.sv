// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 11.4.12.1, 11.6.1: inside a method of a
// specialization, a replication counted by a class local parameter has the
// specialization's width: in C #(3), W = 6 and {W{1'b1}} is 6'h3f, equal to
// a 6-bit vector of ones; in the default C, W = 8. Expected values from the
// LRM (not verified on a commercial simulator).
module top;
  class C #(int N = 4);
    localparam int W = N * 2;
    function bit all_ones();
      logic [W-1:0] v;
      v = '1;
      return v == {W{1'b1}};
    endfunction
    function int replication_width();
      return $bits({W{1'b1}});
    endfunction
  endclass

  C #(3) a;
  C c;
  int failures;

  initial begin
    a = new;
    c = new;
    if (!a.all_ones() || !c.all_ones()) failures++;
    if (a.replication_width() != 6 || c.replication_width() != 8) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
