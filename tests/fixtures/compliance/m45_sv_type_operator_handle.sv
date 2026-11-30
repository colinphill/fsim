// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.23: an object declared `type(h)` with h a class handle
// is a handle of h's class, so its members are selected through it
// (F-K-SV64: the class resolver did not follow the type operator, and
// `self.k` was left unlowered). Vivado xsim 2025.2.1 prints PASS for the
// module's alias_n and stops with SIGSEGV on the method-local type(next),
// so that value is the LRM's.
class Node;
  int k = 7;
  Node next;
  function int follow();
    var type(next) self;
    self = this;
    return self.k;
  endfunction
endclass
module top;
  Node n = new;
  var type(n) alias_n;
  initial begin
    alias_n = n;
    if (n.follow() == 7 && alias_n.k == 7) $display("PASS");
    else $display("FAIL %0d %0d", n.follow(), alias_n.k);
  end
endmodule
