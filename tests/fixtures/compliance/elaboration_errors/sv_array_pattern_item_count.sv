// fsim-expect: FSIM-ELAB-HIR-001 top=top
// fsim-expect-text: an assignment pattern has 2 items for 3 array elements (IEEE 1800-2023 10.9.1)
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9.1: a positional assignment pattern has one item for each
// element of the array.
module top;
  parameter int A [3] = '{1, 2};
  initial $display("%p", A);
endmodule
