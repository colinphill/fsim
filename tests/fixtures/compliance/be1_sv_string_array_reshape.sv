// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.6: unpacked arrays of equivalent element types and the
// same element count are assignable whatever their bounds; string elements
// copy left bound to left bound.
// Values verified on Vivado xsim 2025.2.1.
module top;
  string t[1:3];
  string s[3];
  initial begin
    s[0] = "a"; s[1] = "b"; s[2] = "c";
    t = s;
    if (t[1] == "a" && t[2] == "b" && t[3] == "c") $display("PASS");
    else $display("FAIL %s %s %s", t[1], t[2], t[3]);
  end
endmodule
