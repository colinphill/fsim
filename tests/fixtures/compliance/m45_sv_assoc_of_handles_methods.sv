// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.9.1, 7.9.3: num() and size() of an associative array of
// class handles that a property of another object holds (h.m.num()).
// Values verified on Vivado xsim 2025.2.1.
class item; int v; endclass
class box; item m[int]; endclass
module top;
  initial begin
    automatic box h = new;
    h.m[3] = new;
    h.m[5] = new;
    if (h.m.num() == 2 && h.m.size() == 2 && h.m.exists(5)) $display("PASS");
    else $display("FAIL num %0d", h.m.num());
  end
endmodule
