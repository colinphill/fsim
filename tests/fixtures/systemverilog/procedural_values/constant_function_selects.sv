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

// A class constant has the type and width of its own declaration (6.20.2,
// 8.25.1), whatever the expression that reads it.
class constant_untyped #(int W = 8);
  localparam SUM = 8'd250 + 8'd12;
  localparam INVERTED = ~4'd3;
  localparam byte NARROW = 9'd300 + W;
endclass

// A class constant that selects itself in another specialization has a value
// where the operand that ends the recursion is the only one evaluated
// (IEEE 1800-2023 8.25, 11.4.11).
class constant_factorial #(int N = 5);
  localparam int X = N < 2 ? 1 : N * constant_factorial#(N - 1)::X;
  localparam UNTYPED = N < 2 ? 1 : N * constant_factorial#(N - 1)::UNTYPED;
endclass
// The actual of a bind instance names the target's parameter, not a variable
// of its name where the directive is written (23.11).
int bound_width;
module constant_bind_checker #(parameter int P = 1)();
  int seen = P;
endmodule
module constant_bind_target #(parameter int bound_width = 4)();
endmodule
bind constant_bind_target constant_bind_checker #(.P(bound_width)) bound();

class constant_sum #(int N = 1);
  localparam int X = N + (N > 1 ? constant_sum#(N - 1)::X : 0);
endclass
// A static function computes a constant with the parameters of its own
// specialization; its arguments are read where the call is written (8.25,
// 13.4.3).
class constant_methods #(int N = 2);
  static function int bits_for(int x);
    return $clog2(x);
  endfunction
  static function int own();
    return N;
  endfunction
  static function int add(input int a, input int b);
    return a * 1000 + b + N;
  endfunction
  localparam int WIDTH = bits_for(N);
  localparam int OWN = own();
  localparam int OTHER = constant_methods#(3)::add(N, N);
endclass
// A constant read in another specialization is not the reader's own (8.25).
class constant_twice #(int N = 4);
  localparam int X = N * 2;
  localparam int BOTH = X + (N > 1 ? constant_twice#(N - 1)::X : 0) + X;
endclass
// A constant without a type has the sign of its value (6.20.2).
class constant_valued #(bit [7:0] MASK = 8'hff);
  localparam PLAIN = 8'hf0;
  localparam GIVEN = MASK;
endclass
// An inherited constant belongs to the specialization of the base that the
// extends clause selects (8.13, 8.25).
class constant_base #(int N = 2);
  localparam int D = N * 3;
endclass
class constant_middle #(int M = 3) extends constant_base#(M + 1);
  localparam int G = D + M;
endclass
class constant_outermost #(int K = 1) extends constant_middle#(K * 2);
  localparam int H = D + G + K;
endclass
typedef constant_base#(7) constant_base_7;
class constant_of_typedef extends constant_base_7;
  localparam int E = D;
endclass

module constant_values #(parameter logic [3:0] U = 4'hf, parameter shortint W = 5,
    parameter logic [3:0] X = 4'b0x0z);
  localparam int KEYED[4] = '{1: 1, default: 0};
  localparam bit [7:0] KEYED_DOWN[2:0] = '{2: 9, default: 5};
  localparam int count = 5;
  function automatic int hidden(input int n);
    int count = 0;
    while (n > 0) begin
      count++;
      n--;
    end
    return count;
  endfunction
  function automatic int first_value(input int n);
    int kept = n;
    int twice = kept * 2;
    kept = 7;
    n = 0;
    return twice;
  endfunction
  function automatic int first_values(input int n);
    int kept[2] = '{n, n + 1};
    n = 9;
    return kept[1];
  endfunction
  function automatic int keyed_local(input int n);
    int kept[3] = '{1: n, default: 7};
    return kept[0] * 10 + kept[1];
  endfunction
  localparam int HIDDEN = hidden(3);
  localparam int FIRST_VALUE = first_value(3);
  localparam int FIRST_VALUES = first_values(3);
  localparam int UNTYPED = constant_untyped#(12)::SUM;
  localparam int INVERTED = constant_untyped#(12)::INVERTED;
  localparam int NARROW = constant_untyped#(4)::NARROW;
  int g5 = 0, g6 = 0;
  if (KEYED[1] == 1) begin : keyed_on
    initial g5 = 1;
  end
  if (constant_untyped#(12)::SUM == 6) begin : untyped_on
    initial g6 = 1;
  end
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
  logic [constant_middle#(2)::G - 1:0] inherited;
  localparam int STATIC_WIDTH = constant_methods#(32)::WIDTH;
  localparam int STATIC_OWN = constant_methods#(32)::OWN;
  localparam int STATIC_OTHER = constant_methods#(5)::OTHER;
  localparam int READER = constant_twice#(4)::BOTH;
  localparam UNTYPED_GIVEN = constant_valued#(8'hf0)::GIVEN;
  // A formal argument or variable hides a constant of its name (23.9).
  localparam int hiding = 1;
  localparam byte covered = 2;
  function automatic int hides(input bit [2:0] hiding);
    return hiding;
  endfunction
  function automatic int hides_in_variable(input int n);
    bit [2:0] covered;
    covered = n;
    return covered + 0;
  endfunction
  logic [7:-2] negative_bound;
  longint array_bound;
  // A name hides a constant only from its own declaration on (6.21, 23.9).
  localparam int later_name = 8;
  function [later_name-1:0] hidden_later;
    input [later_name-1:0] later_name;
    hidden_later = later_name;
  endfunction
  localparam int HIDDEN_LATER = $bits(hidden_later(21)) + hidden_later(21);
  `define LATER_RANGE [later_name-1:0]
  function automatic int hidden_later_macro(input logic `LATER_RANGE later_name);
    return later_name + 1;
  endfunction
  localparam int HIDDEN_LATER_MACRO = hidden_later_macro(200);
  constant_bind_target #(6) bind_target();
  int growing[];
  `define READ_HIDING(X) (X)
  function automatic int hides_in_macro(input int hiding);
    int covered;
    covered = 7;
    return `READ_HIDING(int'(hiding + 1)) + `READ_HIDING(8'(covered)) * 100;
  endfunction
  localparam int HIDDEN_FORMAL = hides(5);
  localparam int HIDDEN_VARIABLE = hides_in_variable(5);
  localparam int INHERITED = constant_outermost#(3)::H;
  localparam int THROUGH_TYPEDEF = constant_of_typedef::E;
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
    `CK("array item by index", KEYED[1], 1)
    `CK("array default item", KEYED[3], 0)
    `CK("array item by index, descending", KEYED_DOWN[2] * 10 + KEYED_DOWN[1], 95)
    `CK("generate if array item", g5, 1)
    `CK("array item in a constant function", keyed_local(2), 72)
    `CK("local hides a parameter", hidden(3), 3)
    `CK("constant local hides a parameter", HIDDEN, 3)
    `CK("local keeps its first value", FIRST_VALUE, 6)
    `CK("local array keeps its first values", FIRST_VALUES, 4)
    `CK("untyped class constant", UNTYPED, 6)
    `CK("untyped class constant in an expression", constant_untyped#(12)::SUM + 0, 6)
    `CK("untyped class constant complement", INVERTED, 12)
    `CK("typed class constant", NARROW, 48)
    `CK("generate if untyped class constant", g6, 1)
    chain = new;
    `CK("class chain in method", chain.width(), 20)
    `CK("class chain with array", constant_chain#(9, '{3, 4})::S, 24)
    `CK("class chain in static method", constant_chain#(9, '{3, 4})::sum_width(), 24)
    `CK("recursive class constant", constant_factorial#(4)::X, 24)
    `CK("recursive untyped class constant", constant_factorial#(6)::UNTYPED, 720)
    `CK("deep recursive class constant", constant_sum#(1000)::X, 500500)
    `CK("class constant of a static function", STATIC_WIDTH, 5)
    `CK("class constant of a function without arguments", STATIC_OWN, 32)
    `CK("arguments of another specialization's function", STATIC_OTHER, 5008)
    `CK("class constant of two specializations", READER, 22)
    `CK("sign of an untyped class constant", constant_valued#()::PLAIN < 8'sd1, 0)
    `CK("shift of an untyped class constant", constant_valued#()::PLAIN >>> 1, 120)
    `CK("sign of an untyped parameter's copy", UNTYPED_GIVEN >>> 1, 120)
    array_bound = $right(negative_bound);
    `CK("negative array bound in a wider variable", array_bound, -2)
    `CK("negative array bound in a cast", longint'($low(negative_bound)), -2)
    `CK("formal declared after the range that names a constant", HIDDEN_LATER, 29)
    `CK("the same range from a macro", HIDDEN_LATER_MACRO, 201)
    `CK("the same range from a macro at run time", hidden_later_macro(200), 201)
    `CK("bind actual with the name of a variable", bind_target.bound.seen, 6)
    growing = new[3];
    array_bound = $increment(growing);
    `CK("increment of a dynamic array in a wider variable", array_bound, -1)
    `CK("increment of a dynamic array in a cast", longint'($increment(growing)), -1)
    begin
      int covered;
      logic [31:0] marked;
      covered = 7;
      marked = 0;
      marked[covered] = 1;
      `CK("variable hiding a constant in a macro argument", int'(covered + 1), 8)
      `CK("bit selected by such a variable", marked[covered], 1'b1)
      `CK("cast of such a variable", 8'(covered), 8'd7)
    end
    `CK("formal and variable hiding constants in a macro", hides_in_macro(5), 706)
    `CK("formal hiding a constant", HIDDEN_FORMAL, 5)
    `CK("variable hiding a constant", HIDDEN_VARIABLE, 5)
    `CK("inherited class constant", constant_middle#(2)::G, 11)
    `CK("inherited class constant as a range", $bits(inherited), 11)
    `CK("constants inherited through two classes", INHERITED, 51)
    `CK("constant inherited through a typedef", THROUGH_TYPEDEF, 21)
    `CK("class chain default", constant_chain#()::sum_width(), 14)
  end
endmodule

// A variable and a net hide the compilation unit's constant of their name
// (6.21, 23.9), also where the parser reads the use a second time: the
// arguments of a base class (8.17) and a covergroup's option (19.7).
localparam int HIDDEN_OUTSIDE = 4;

module hiding_declarations;
  int HIDDEN_OUTSIDE = 7;
  int sampled;
  class base_given;
    int given;
    function new(int value); given = value; endfunction
  endclass
  class derived_given extends base_given(int'(HIDDEN_OUTSIDE + 1));
    int own;
    function new(); own = 1; endfunction
  endclass
  covergroup counted;
    option.at_least = int'(HIDDEN_OUTSIDE + 1);
    coverpoint sampled { bins one = {1}; }
  endgroup
  counted group;
  if (1) begin : with_net
    wire [7:0] HIDDEN_OUTSIDE = 9;
    initial begin
      #1;
      `CK("net hiding a constant in a cast", int'(HIDDEN_OUTSIDE + 1), 10)
      `CK("net hiding a constant in a size cast", 8'(HIDDEN_OUTSIDE), 8'd9)
    end
  end
  initial begin
    automatic derived_given object = new;
    group = new;
    `CK("variable hiding a constant in base class arguments", object.given, 8)
    `CK("variable hiding a constant in a covergroup option", group.option.at_least, 8)
  end
endmodule

module top;
  constant_values values();
  hiding_declarations hiding();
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
