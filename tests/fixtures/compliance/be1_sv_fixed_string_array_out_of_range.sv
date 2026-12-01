// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.4.6: reading a fixed-size string array with an index
// outside its bounds returns "" and writing one does nothing.
// Values verified on Vivado xsim 2025.2.1.
module top;
  string s[3];
  int k = 5;
  initial begin
    s[0] = "a";
    s[k] = "z";
    if (s[k] == "" && s[0] == "a" && s[1] == "" && s[2] == "") $display("PASS");
    else $display("FAIL [%s] %s", s[k], s[0]);
  end
endmodule
