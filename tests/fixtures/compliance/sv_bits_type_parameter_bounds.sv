// fsim: top=sv_bits_type_parameter_bounds std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 20.6.2: $bits of a data type is the number of bits of that
// type; packed bounds that name a parameter or localparam of the enclosing
// module or class take its value in each specialization (7.4.1, 8.25).
// Expected values are from the LRM; not yet verified on a commercial
// simulator.
class bits_owner;
  localparam int W0 = 6;
  function int width();
    logic [W0-1:0] v;
    return $bits(v) + 100 * $bits(logic [W0-1:0]);
  endfunction
endclass

class bits_param #(int N = 5);
  localparam int W = N + 1;
  function int width();
    return $bits(logic [N-1:0]);
  endfunction
  function int nested();
    return $bits(bit [1:0][W-1:0]);
  endfunction
endclass

module bits_module #(parameter int N = 5);
  localparam int K = N - 2;
  int width;
  initial width = $bits(logic [N-1:0]) + 100 * $bits(reg [0:K-1]);
endmodule

module sv_bits_type_parameter_bounds;
  localparam int M = 7;
  localparam int B = $bits(logic [M-1:0]);
  bits_module #(9) wide();
  bits_module narrow();

  initial begin
    static bits_owner owner = new;
    static bits_param #(9) nine = new;
    static bits_param defaulted = new;
    #1;
    if ($bits(logic [6:0]) != 7)
      $fatal(1, "$bits of a literal-bounded type: %0d", $bits(logic [6:0]));
    if ($bits(logic [M-1:0]) != 7)
      $fatal(1, "$bits of a localparam-bounded type: %0d",
        $bits(logic [M-1:0]));
    if ($bits(logic [1:0][M-1:0]) != 14)
      $fatal(1, "$bits of a two-dimension type: %0d",
        $bits(logic [1:0][M-1:0]));
    if ($bits(bit [0:M]) != 8)
      $fatal(1, "$bits of an ascending type: %0d", $bits(bit [0:M]));
    if (B != 7)
      $fatal(1, "$bits of a type in a constant expression: %0d", B);
    if (owner.width() != 606)
      $fatal(1, "$bits of a class-localparam-bounded type: %0d",
        owner.width());
    if (nine.width() != 9 || nine.nested() != 20)
      $fatal(1, "$bits in bits_param #(9): %0d %0d", nine.width(),
        nine.nested());
    if (defaulted.width() != 5 || defaulted.nested() != 12)
      $fatal(1, "$bits in bits_param #(5): %0d %0d", defaulted.width(),
        defaulted.nested());
    if (wide.width != 709)
      $fatal(1, "$bits in bits_module #(9): %0d", wide.width);
    if (narrow.width != 305)
      $fatal(1, "$bits in bits_module #(5): %0d", narrow.width);
    $display("PASS");
    $finish;
  end
endmodule
