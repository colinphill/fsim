// SPDX-License-Identifier: Apache-2.0
// A function call in a select index runs when the select is evaluated
// (IEEE 1800-2023 11.5.1, 13.4.3): a function that reads a variable
// declared outside it is not a constant function, so its call is never
// folded to that variable's initial value; a compound assignment evaluates
// its target's index once (11.4.1). A constant function's call in a
// continuous assignment's select is a constant expression (10.3), so the
// two assignments drive distinct bits of the variable (6.5).
int x = 0;

function int identity(input int v);
  return v;
endfunction

// A constant function's result starts with x in every bit of its return
// type, whose width a parameter gives (13.4.1, 6.8), and a loop writes them
// all.
module parameterized_result #(parameter int W = 40);
  function automatic logic [W-1:0] alternating();
    for (int i = 0; i < W; i++) alternating[i] = i[0];
  endfunction
  function automatic logic [W-1:0] untouched();
    untouched[0] = 1'b1;
  endfunction
  localparam logic [W-1:0] P = alternating();
  localparam logic [W-1:0] Q = untouched();
  initial begin
    if (P !== {W / 2 {2'b10}})
      $fatal(1, "a constant function wrote a result of %0d bits as %h", W, P);
    if (Q !== {{W - 1 {1'bx}}, 1'b1})
      $fatal(1, "a constant function's result of %0d bits starts as %b", W, Q);
  end
endmodule

module top;
  parameterized_result r40();
  parameterized_result #(72) r72();
  int arr[5];
  bit [4:0] a_in;
  bit [4:0] a_out;

  function int bump();
    x += 1;
    return 1;
  endfunction

  function int read_x();
    return x;
  endfunction

  assign a_out[identity(3)] = a_in[identity(3)];
  assign a_out[1] = a_in[1];

  initial begin
    arr[bump()] = 5;
    $display("x %0d arr1 %0d", x, arr[1]);
    arr[bump()] += 2;
    $display("x %0d arr1 %0d", x, arr[1]);
    x = 3;
    arr[read_x()] = 9;
    $display("arr3 %0d arr0 %0d", arr[3], arr[0]);
    a_in = 5'b01010;
    #1 $display("a_out %b", a_out);
  end
endmodule
