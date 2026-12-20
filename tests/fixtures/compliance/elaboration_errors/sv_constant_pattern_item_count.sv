// fsim-expect: FSIM-ELAB-PARAM-005 top=top
// fsim-expect-text: an assignment pattern has 2 items for 128 array elements (IEEE 1800-2023 10.9.1)
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9.1, 11.10: a vector is an array of single bits for an
// assignment pattern, so a positional pattern gives one item per bit. Two
// 64-bit items are no concatenation.
module top;
  parameter logic [127:0] P = '{64'd1, 64'd2};
  initial $display("%h", P);
endmodule
