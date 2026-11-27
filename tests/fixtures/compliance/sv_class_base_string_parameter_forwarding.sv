// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 8.25, 6.20.2: a derived class forwards its own string
// value parameter to its base's string parameter in the extends clause, and
// binds the base's real parameter: D #("dd") has the base S #("dd", 0.25),
// the default D has S #("pp", 0.25).
module top;
  class S #(string NAME = "dflt", real SCALE = 1.5);
    function string name();
      return NAME;
    endfunction
    function real scaled(int x);
      return x * SCALE;
    endfunction
  endclass

  class D #(string P = "pp") extends S #(P, 0.25);
  endclass

  int failures;

  initial begin
    static D #("dd") d = new;
    static D e = new;
    if (d.name() != "dd" || e.name() != "pp") failures++;
    if (d.scaled(4) != 1.0 || e.scaled(8) != 2.0) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d", failures);
  end
endmodule
