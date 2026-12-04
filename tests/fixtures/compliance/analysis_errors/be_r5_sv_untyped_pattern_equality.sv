// fsim-expect: FSIM-SV-SEM-486
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 10.9: an assignment pattern without a type "shall be used
// only in assignment-like contexts", which give it its type; an operand of
// an equality operator is not one. Each comparison below writes an untyped
// pattern as an operand (owner ruling 12-04, gate BE); the typed form
// `int_queue_t'{1, 2}` is the legal spelling. Vivado xsim 2025.2.1 runs all
// three, recorded as X-BE-R5-APEQ.
module top;
  typedef int int_queue_t[$];
  typedef int fixed_t[3];
  int q[$] = '{1, 2};
  fixed_t f = '{1, 2, 3};
  bit ok;
  initial begin
    ok = q == '{1, 2};
    ok = '{1, 2, 3} != f;
    ok = q == int_queue_t'{1, 2};
  end
endmodule
