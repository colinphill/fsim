// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 12.7.3, 20.7, 6.11.1, 7.4.1: a foreach loop variable may
// select each dimension of its array, an integral element's own included:
// an enumeration and a packed structure or union are integral (6.11.1),
// and the array query functions describe a dimension of an integral type
// (20.7), so each has one, as an integer atom does (owner Q-m45-33). A
// packed array over an enumeration has its own dimensions and the
// enumeration's (7.4.1 allows enumerated types as packed array elements).
// F-K-SV80: packed dimensions over a typedef of packed dimensions over an
// enumeration (`pair_t [2:0]`) composed without the enumeration's 32 bits
// (6 instead of 192). Vivado xsim 2025.2.1 rejects packed dimensions over
// an enumeration (VRFC 10-3184, against 7.4.1) and a second loop variable
// over a packed structure element (VRFC 10-9240); it accepts one over an
// enumeration element.
module top;
  typedef enum {A0, A1} ei_t;
  typedef enum logic [3:0] {B0, B1} el_t;
  typedef struct packed { bit [3:0] a; bit [3:0] b; } ps_t;
  typedef union packed { bit [7:0] a; byte b; } pu_t;
  typedef ei_t [1:0] pair_t;
  ei_t ei[2];
  el_t el[2];
  ei_t [1:0] epa[2];
  ps_t ps[2];
  pu_t pu[2];
  ps_t [1:0] pspa[2];
  pair_t [2:0] nest[2];
  pair_t [2:0] packed_nest;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    int n_ei, n_el, n_epa, n_ps, n_pu, n_pspa, n_nest, ones;
    ps[1] = 8'hA5;
    foreach (ei[i, j]) n_ei++;
    foreach (el[i, j]) n_el++;
    foreach (epa[i, j, k]) n_epa++;
    foreach (ps[i, j]) begin n_ps++; if (i == 1 && ps[i][j]) ones++; end
    foreach (pu[i, j]) n_pu++;
    foreach (pspa[i, j, k]) n_pspa++;
    foreach (nest[i, j, k, l]) n_nest++;
    check("ei", n_ei, 64);
    check("el", n_el, 8);
    check("epa", n_epa, 128);
    check("ps", n_ps, 16);
    check("ps ones", ones, 4);
    check("pu", n_pu, 16);
    check("pspa", n_pspa, 32);
    check("nest", n_nest, 384);
    check("$bits(packed_nest)", $bits(packed_nest), 192);
    check("$dimensions(packed_nest)", $dimensions(packed_nest), 3);
    check("$size(packed_nest, 3)", $size(packed_nest, 3), 32);
    packed_nest[2][1] = A1;
    packed_nest[0][0] = A1;
    check("packed_nest[2][1]", packed_nest[2][1], 1);
    check("packed_nest[0][0]", packed_nest[0][0], 1);
    check("packed_nest[1][1]", packed_nest[1][1], 0);
    check("packed_nest bits", $countones(packed_nest), 2);
    if (errors == 0) $display("PASS");
  end
endmodule
