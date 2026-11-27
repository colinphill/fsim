// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 6.20.2, 6.24.1, 8.25: a class value parameter with a
// declared type takes its actual converted to that type. An int formal is
// 2-state, so a 4-state actual 4'b1x0z reads as 8 (x and z bits become 0)
// and W * 2 is 16; a logic [3:0] formal keeps the x and z bits; a
// parameter without a type keeps the actual's type and value. Expected
// values follow from the LRM; not verified on a commercial simulator.
class C #(int W = 1, logic [3:0] L = 4'd0, parameter P = 0);
  function int doubled(); return W * 2; endfunction
  function int width_value(); return W; endfunction
  function logic [3:0] logic_value(); return L; endfunction
  function logic [3:0] untyped_value(); return P; endfunction
endclass

module top;
  localparam logic [3:0] N = 4'b1x0z;
  C #(N, N, N) c;
  initial begin
    c = new;
    if (c.width_value() === 8 && c.doubled() === 16
        && c.logic_value() === 4'b1x0z && c.untyped_value() === 4'b1x0z)
      $display("PASS");
    else
      $display("FAIL %0d %0d %b %b", c.width_value(), c.doubled(),
        c.logic_value(), c.untyped_value());
  end
endmodule
