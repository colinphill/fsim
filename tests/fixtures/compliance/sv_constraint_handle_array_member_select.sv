// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 18.5.9, 18.5.12 and 8.18: a constraint selects a member of
// each object of an array of rand class handles (`o[i].m`); the member is the
// property of the handles' declared class (of two rand properties), and the
// solver variable is the one each object holds (gate BE R5: found by the
// selected property's identity, never by matching variable names).
class inner;
  rand bit [3:0] m;
  rand bit [3:0] b;
endclass
class outer;
  rand inner o[2];
  function new;
    foreach (o[i]) o[i] = new;
  endfunction
  constraint c {
    foreach (o[i]) {
      o[i].m == i + 3;
    }
  }
endclass
module top;
  initial begin
    static outer x = new;
    if (!x.randomize())
      $display("FAIL randomize");
    else if (x.o[0].m == 3 && x.o[1].m == 4)
      $display("PASS");
    else
      $display("FAIL m=%0d,%0d", x.o[0].m, x.o[1].m);
  end
endmodule
