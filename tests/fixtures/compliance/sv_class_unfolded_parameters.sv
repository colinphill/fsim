// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.20.2: string and real value parameters of a class
// take their actuals in each specialization, in its methods and in a
// static method.
module top;
  class S #(string NAME = "dflt", real SCALE = 1.5);
    function string name();
      return NAME;
    endfunction
    function real scaled(int x);
      return x * SCALE;
    endfunction
    static function string tag();
      return {NAME, "!"};
    endfunction
  endclass

  int failures;

  initial begin
    static S #("abc", 2.5) a = new;
    static S b = new;
    static S #(.NAME("q")) c = new;
    if (a.name() != "abc" || b.name() != "dflt" || c.name() != "q")
      failures++;
    if (a.scaled(4) != 10.0 || b.scaled(2) != 3.0 || c.scaled(2) != 3.0)
      failures++;
    if (S#()::tag() != "dflt!") failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
