// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25.1, 8.23, 6.19.5, 12.7.3: an enumeration typedef of a
// class with parameters, selected through a specialization
// (`C#(8)::level_t`), keeps its literals and methods, and the loop variable
// of `foreach (c.by_level[k])` over a property indexed by that typedef has
// the typedef's type in the module, which does not see the class's names
// (F-K-SV49). Confirmed on Vivado xsim 2025.2.1.
class C #(parameter int W = 4);
  typedef enum {LOW, MID, HIGH} level_t;
  level_t lv = MID;
  int by_level[level_t];
  bit [W-1:0] width_mark;
endclass

module top;
  initial begin
    static C#(8) c = new;
    C#(8)::level_t x;
    string seen;
    x = c.lv.next();
    c.by_level[C#(8)::LOW] = 6;
    c.by_level[C#(8)::HIGH] = 5;
    foreach (c.by_level[k])
      seen = {seen, $sformatf("%s=%0d ", k.name(), c.by_level[k])};
    seen = {seen, $sformatf("X%s P%s N%0d W%0d", x.name(), c.lv.prev().name(),
        c.by_level.num(), $bits(c.width_mark))};
    $display("%s", seen);
    if (seen == "LOW=6 HIGH=5 XHIGH PLOW N2 W8")
      $display("PASS");
    else
      $display("FAIL");
  end
endmodule
