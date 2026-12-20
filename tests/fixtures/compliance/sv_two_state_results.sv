// fsim: top=sv_two_state_results std=2017
// SPDX-License-Identifier: Apache-2.0
// No two-state variable, function result or structure member ever holds x or z: an operation with a
// four-state operand, a division by zero and a select outside a vector give x, which converts to 0
// where the value is assigned or returned (IEEE 1800-2017 6.3.1, 11.4.3, 11.5.1, 13.4.1).
module sv_two_state_results;
  logic [7:0] d = 8'b1x0z_0x11;  // reads 8'b1000_0011 = 131 where two-state
  int failures = 0;

  class holder;
    typedef struct packed { bit [7:0] a; logic [3:0] l; } pair_t;
    pair_t p;
    bit [7:0] v;
    function bit [7:0] plain(logic [7:0] x);
      return x;
    endfunction
    static function bit [7:0] shared(logic [7:0] x);
      return x;
    endfunction
    virtual function bit [7:0] dynamic_one(logic [7:0] x);
      return x;
    endfunction
  endclass

  function automatic bit [7:0] returned(logic [7:0] x);
    return x;
  endfunction
  function automatic bit [7:0] through_local(logic [7:0] x);
    bit [7:0] copy;
    copy = x;
    return copy | x;
  endfunction
  function automatic void check(logic [31:0] actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %b, expected %b", what, actual, expected);
    end
  endfunction

  bit [7:0] b, ones = 8'hff;
  int whole, zero = 0;
  logic [15:0] modulus = 300;
  holder h = new;

  initial begin
    b = 5;
    b = b ^ d;
    check(b, 8'b1000_0010, "xor");
    b = 5;
    b ^= d;
    check(b, 8'b1000_0010, "compound xor");
    b = 5;
    b |= d;
    check(b, 8'b1000_0111, "compound or");
    b = 8'h0f;
    b &= d;
    check(b, 8'b0000_0011, "compound and");
    b = 5;
    b += d;
    check(b, 0, "compound add");
    b = 5;
    b <<= d[6];
    check(b, 0, "compound shift");
    b = 5;
    b[3:0] ^= d[3:0];
    check(b, 8'b0000_0010, "part xor");
    b = 5;
    b[1] ^= d[6];
    check(b, 5, "bit xor");
    b = ones - d;
    check(b, 0, "subtraction");
    begin
      automatic bit [7:0] inner = 5;
      inner = inner ^ d;
      check(inner, 8'b1000_0010, "automatic variable");
    end
    whole = 5;
    whole ^= d;
    check(whole, 32'b1000_0010, "int xor");
    whole = 5;
    whole = whole / zero;
    check(whole, 0, "division by zero");
    whole = 5;
    whole %= zero;
    check(whole, 0, "modulus by zero");
    whole = 5;
    whole /= zero;
    check(whole, 0, "compound division by zero");
    whole = 5;
    whole += d;
    check(whole, 0, "int compound add");
    b = 200;
    b %= modulus;
    check(b, 200, "modulus by a wider operand");
    b = 200;
    b /= modulus;
    check(b, 0, "quotient by a wider operand");
    whole = 7;
    whole %= 64'h1_0000_0005;
    check(whole, 7, "modulus by a 64-bit operand");
    whole = zero ** -1;
    check(whole, 0, "negative power of zero");
    if ((5 / zero) !== 'x) begin
      failures++;
      $display("FAIL a quotient by zero is not x");
    end
    b = ones[d[2:0]];
    check(b, 0, "unknown index");
    for (int i = 8; i < 9; i++) b = ones[i];
    check(b, 0, "index outside the vector");
    check(returned(d), 131, "function result");
    check(through_local(d), 131, "function result of an operation");
    check(h.plain(d), 131, "method result");
    check(holder::shared(d), 131, "static method result");
    check(h.dynamic_one(d), 131, "virtual method result");
    h.p = '0;
    h.p.a = d;
    h.p.l = d[3:0];
    if (h.p !== 12'b1000_0011_0x11) begin
      failures++;
      $display("FAIL members of a class property %b", h.p);
    end
    h.p.a[7:4] = d[7:4];
    check(h.p.a, 131, "part of a member");
    h.v = 0;
    h.v[7:4] = d[7:4];
    h.v[b[0] +: 2] = d[5:4];
    check(h.v, 8'b1000_0000, "part of a property");
    h.v = 5;
    h.v ^= d;
    check(h.v, 8'b1000_0010, "property xor");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
