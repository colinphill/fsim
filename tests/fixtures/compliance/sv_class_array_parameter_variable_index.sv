// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 7.4.6, 10.9.1, 12.7.3: inside a method, an unpacked
// array value parameter of a class indexed by a variable reads the
// specialization's element, and foreach iterates its elements. A
// positional pattern fills elements from the left bound: VALS[0:2] of
// A #('{4, 5, 6}) holds 4, 5, 6; R[2:0] of '{7, 8, 9} holds R[2] = 7,
// R[1] = 8, R[0] = 9. An index out of bounds reads 0 for int (7.4.6).
module top;
  class A #(int VALS[3] = '{1, 2, 3}, int R[2:0] = '{7, 8, 9});
    function int at(int i);
      return VALS[i];
    endfunction
    function int sum();
      int s = 0;
      foreach (VALS[i]) s += VALS[i] * (i + 1);
      return s;
    endfunction
    function int r_at(int i);
      return R[i];
    endfunction
  endclass

  int failures;

  initial begin
    static A #('{4, 5, 6}) a = new;
    static A d = new;
    if (a.at(0) != 4 || a.at(1) != 5 || a.at(2) != 6 || a.at(3) != 0)
      failures++;
    if (a.sum() != 32 || d.sum() != 14)
      failures++;
    if (d.at(1) != 2 || d.r_at(2) != 7 || d.r_at(0) != 9) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
