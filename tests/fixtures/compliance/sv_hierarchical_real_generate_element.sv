// fsim: top=sv_hierarchical_real_generate_element
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 23.6, 27.4, 23.3.3.5: a hierarchical name through an
// element of a loop generate or of an instance array (`g[1].c.r`,
// `arr[0].r`) denotes the real variable of that element: read, assigned and
// used in real arithmetic as a real, like `a.r` or a name through an
// unindexed generate block.
module sv_hierarchical_real_generate_element_leaf #(parameter int QUARTERS = 0);
  real r;
  initial r = QUARTERS / 4.0;
endmodule

module sv_hierarchical_real_generate_element;
  sv_hierarchical_real_generate_element_leaf #(.QUARTERS(5)) a ();
  for (genvar i = 0; i < 2; i++) begin : g
    sv_hierarchical_real_generate_element_leaf #(.QUARTERS(10 + 4 * i)) c ();
  end
  sv_hierarchical_real_generate_element_leaf #(.QUARTERS(3)) arr [1:0] ();
  real copy, sum;
  initial begin
    #1;
    copy = g[1].c.r;
    sum = g[0].c.r + a.r + arr[0].r;
    if (copy == 3.5 && sum == 4.5 && g[0].c.r * 2.0 == 5.0)
      $display("PASS");
    else
      $display("FAIL copy=%f sum=%f g0=%f arr0=%f", copy, sum, g[0].c.r,
        arr[0].r);
  end
endmodule
