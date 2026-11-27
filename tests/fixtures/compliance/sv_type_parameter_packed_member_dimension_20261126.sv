// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.4.1, 7.2.1, 6.20.3: a packed structure member `U [1:0] p`
// over a module type parameter U is a packed array of two U elements: with
// U = logic [2:0], `s.p[1]` selects bits [5:3] of p and a write of an
// element replaces exactly those bits. Expected values from the LRM and
// Vivado xsim 2025.2.1.
module m #(type U = logic [3:0]) (output int failures);
  typedef struct packed {
    U [1:0] p;
    logic q;
  } s_t;
  s_t s;
  U [1:0] w;
  initial begin
    failures = 0;
    s = 7'h55;
    if (s.p != 6'h2a || s.p[1] != 3'h5 || s.p[0] != 3'h2 || s.q != 1'b1) begin
      $display("FAIL read p=%h p1=%h p0=%h q=%b", s.p, s.p[1], s.p[0], s.q);
      failures++;
    end
    s = '0;
    s.p[1] = 4'hA;
    if (s.p != 6'h10 || s != 7'h20) begin
      $display("FAIL element write p=%h s=%h", s.p, s);
      failures++;
    end
    s.p[0] = 3'h7;
    if (s.p != 6'h17 || $bits(s) != 7) begin
      $display("FAIL second write p=%h bits=%0d", s.p, $bits(s));
      failures++;
    end
    w = 6'h21;
    w[1] = 3'h5;
    if (w != 6'h29) begin
      $display("FAIL variable w=%h", w);
      failures++;
    end
  end
endmodule

module top;
  int failures;
  m #(.U(logic [2:0])) u (failures);
  initial begin
    #1;
    if (failures == 0) $display("PASS");
  end
endmodule
