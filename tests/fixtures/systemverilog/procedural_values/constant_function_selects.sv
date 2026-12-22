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

// Constants: the size, sign and value of parameters, casts, enumeration
// literals, selects and generate choices (IEEE 1800-2023 5.7.1, 6.19, 6.20,
// 6.24.1, 8.25, 11.5.1, 11.8, 12.4, 12.5, 27.5).
package constant_types;
  typedef logic signed [3:0] nibble_t;
  typedef enum logic signed [3:0] { LOW = -2, NEXT } level_t;
  typedef enum logic [1:0] { D, E, F } step_t;
endpackage

class constant_holder #(parameter P = 1, parameter constant_types::nibble_t N = -1);
  localparam byte B = 300 + N;
  localparam bit [3:0] M = ~4'h1;
  typedef logic [$bits(P)-1:0] of_p;
  static function int bits_of_p(); return $bits(of_p); endfunction
  static function int wide_n(); return N; endfunction
endclass

// A local parameter that reads others, in a method and through the class
// (8.25): both have the specialization's value.
class constant_chain #(int N = 5, bit [3:0] A[2] = '{1, 2});
  localparam int W = N + 1;
  localparam int V = W * 2;
  localparam int S = A[1] + V;
  function int width(); return $bits(bit [V-1:0]); endfunction
  static function int sum_width(); return $bits(bit [S-1:0]); endfunction
endclass

// A generate condition that reads a constant of a class selected through an
// inherited typedef (8.25.1, 27.5).
class constant_outer #(int K = 2);
  typedef constant_chain #(K + 1) chain_t;
endclass
class constant_derived extends constant_outer #(5);
endclass

module constant_values #(parameter logic [3:0] U = 4'hf, parameter shortint W = 5,
    parameter logic [3:0] X = 4'b0x0z);
  import constant_types::*;
  localparam int S1 = nibble_t'(4'hf);
  localparam int S2 = LOW;
  localparam int S3 = LOW < 0;
  localparam C1 = byte'(~U);
  localparam C2 = 16'(~U);
  localparam C3 = 4'($unsigned('1));
  localparam E1 = {E, F};
  localparam E2 = $bits(E);
  localparam I1 = W[100];
  localparam I2 = U[7];
  localparam logic T1 = X ? 1'b0 : 1'b1;
  localparam A1 = (8'sd1 - 8'sd2) >>> 1;
  localparam A2 = {8'hff + 8'h01};
  localparam logic [8:0] A3 = 8'hff + 8'h01;
  function automatic step_t third(); step_t s; s = D; return s.next.next; endfunction
  function automatic int fact(input int n); return n < 2 ? 1 : n * fact(n - 1); endfunction
  localparam step_t N1 = third();
  localparam int F1 = fact(6);
  int g1 = 0, g2 = 0, g3 = 0;
  if (X) begin initial g1 = 1; end else begin initial g1 = 2; end
  case (X)
    4'b0000: initial g2 = 1;
    4'b0x0z: initial g2 = 2;
    4'b0x0z: initial g2 = 3;
    default: initial g2 = 4;
  endcase
  case (nibble_t'(-1))
    8'hff: initial g3 = 1;
    8'h0f: initial g3 = 2;
    default: initial g3 = 3;
  endcase
  constant_chain #(9) chain;
  int g4;
  if (constant_derived::chain_t::V == 14) initial g4 = 1;
  else initial g4 = 2;
  // A two-state object or member written with x or z holds 0 (6.11.2).
  typedef struct packed { logic [3:0] a; bit [5:0] b; } mixed_t;
  function automatic mixed_t mixed(input logic [5:0] i);
    mixed.a = 4'bz;
    mixed.b = i;
  endfunction
  function automatic bit [7:0] two_state(input logic [7:0] i);
    two_state = 8'hff;
    two_state[0] = i[0];
    two_state[7:4] = i[7:4];
  endfunction
  localparam mixed_t MIXED = mixed(6'b1x01z0);
  // The structure holds four states; a two-state member read from it holds
  // two (7.2.1).
  localparam mixed_t UNKNOWN = 10'bx;
  localparam logic [5:0] READ_B = UNKNOWN.b;
  localparam logic [3:0] READ_A = UNKNOWN.a;
  function automatic logic [5:0] read_local();
    mixed_t local_value;
    local_value = 'x;
    return local_value.b;
  endfunction
  localparam logic [5:0] READ_LOCAL = read_local();
  localparam logic [7:0] TWO_STATE = two_state(8'b1x0z111x);
  initial begin
    #1;
    `define CK(NAME, GOT, WANT) if ((GOT) !== (WANT)) $display("%s is %b", NAME, GOT);
    `CK("typedef sign", S1, -1)
    `CK("enum sign", S2, -2)
    `CK("enum compare", S3, 1)
    `CK("byte cast", C1, 8'shf0)
    `CK("size cast", C2, 16'hfff0)
    `CK("fill cast", C3, 4'h1)
    `CK("enum concat", E1, 4'b0110)
    `CK("enum bits", E2, 2)
    `CK("select two-state", I1, 1'b0)
    `CK("select four-state", I2, 1'bx)
    `CK("x condition", T1, 1'bx)
    `CK("signed shift", A1, 8'shff)
    `CK("self width", A2, 8'h00)
    `CK("context width", A3, 9'h100)
    `CK("enum next", N1, F)
    `CK("recursion", F1, 720)
    `CK("generate if x", g1, 2)
    `CK("generate case x", g2, 2)
    `CK("generate case width", g3, 2)
    `CK("class cast", constant_holder#(3)::B, 8'sd43)
    `CK("class not", constant_holder#(3)::M, 4'he)
    `CK("class x bits", constant_holder#(12'hx1f)::bits_of_p(), 12)
    `CK("class 72 bits", constant_holder#(72'h1)::bits_of_p(), 72)
    `CK("class sign", constant_holder#(1, 4'hd)::wide_n(), -3)
    `CK("class enum", constant_holder#(constant_types::LOW)::bits_of_p(), 4)
    `CK("generate if class constant", g4, 1)
    `CK("two-state member", MIXED, 10'bzzzz100100)
    `CK("two-state bits", TWO_STATE, 8'b10001110)
    `CK("two-state member read", READ_B, 6'b000000)
    `CK("four-state member read", READ_A, 4'bxxxx)
    `CK("two-state member of a local", READ_LOCAL, 6'b000000)
    chain = new;
    `CK("class chain in method", chain.width(), 20)
    `CK("class chain with array", constant_chain#(9, '{3, 4})::S, 24)
    `CK("class chain in static method", constant_chain#(9, '{3, 4})::sum_width(), 24)
    `CK("class chain default", constant_chain#()::sum_width(), 14)
  end
endmodule

module top;
  constant_values values();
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
