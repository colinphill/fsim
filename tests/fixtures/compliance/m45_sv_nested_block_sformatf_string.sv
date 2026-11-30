// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 21.3.3, 6.16, 9.3.1: $sformatf formats a string variable
// with %s wherever the variable is visible, here one declared in an
// enclosing begin-end block and named in a nested block and in a foreach
// body block (F-K-SV46: it was rejected as FSIM-ELAB-SVSTRING-019 when named
// in a block nested inside its own). Values verified on Vivado xsim 2025.2.1.
module top;
  int failures;
  string seen;
  int names[string];
  initial begin
    begin
      automatic string s = "x";
      begin seen = $sformatf("n%s ", s); end
      begin begin seen = {seen, $sformatf("[%s]", s)}; end end
    end
    if (seen != "nx [x]") failures++;
    names["p"] = 1; names["r"] = 2;
    seen = "";
    foreach (names[k]) begin seen = {seen, $sformatf("%s=%0d ", k, names[k])}; end
    if (seen != "p=1 r=2 ") failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL count %0d seen '%s'", failures, seen);
  end
endmodule
