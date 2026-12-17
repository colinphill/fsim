// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 13.5.2 (inout arguments are copied back on return): a
// function returning string with an inout 128-bit argument passes the
// formal's final value back at each call (audit r23 F2: the copy-back read
// an unwritten frame register and failed).
package p5;
  function automatic string fs(inout logic [127:0] x, input logic [127:0] y);
    x = x + y;
    return $sformatf("%h", x[15:0]);
  endfunction
endpackage

module top;
  import p5::*;
  logic [127:0] a = 128'h10, b = 128'h3;
  string s1, s2;
  initial begin
    s1 = fs(a, b);
    if (s1 != "0013" || a != 128'h13) $fatal(1, "first call %s %h", s1, a);
    s2 = fs(a, b);
    if (s2 != "0016" || a != 128'h16) $fatal(1, "second call %s %h", s2, a);
    $display("PASS");
  end
endmodule
