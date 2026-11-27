// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 8.25.1, 11.4.12.2: a string class parameter in a
// string concatenation inside a static method called through a class scope
// (`S #("z")::tag()`) and inside an instance method is the
// specialization's value, not the default. Expected values from the LRM
// (not verified on a commercial simulator).
module top;
  class S #(string NAME = "dflt");
    static function string tag();
      return {NAME, "!"};
    endfunction
    function string twice();
      return {NAME, NAME};
    endfunction
  endclass

  S #("abc") s;
  int failures;

  initial begin
    s = new;
    if (S #("z")::tag() != "z!" || S #()::tag() != "dflt!") failures++;
    if (s.twice() != "abcabc") failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
