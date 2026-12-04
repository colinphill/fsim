// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.12.2, 7.12.4: sort()/rsort() with a key that reads
// item.index order by each element's original index (a fixed-size array's
// declared index).
// Queue values verified on Vivado xsim 2025.2.1 (its kernel aborts on the
// fixed-size case).
module top;
  // An equality operand takes a typed pattern (10.9: an untyped '{...} needs
  // an assignment-like context).
  typedef int int_queue_t[$];
  int q[$] = '{3, 1, 2};
  int a[2:4] = '{5, 9, 1};
  initial begin
    bit ok;
    ok = 1;
    q.sort() with (item.index);
    ok &= q == int_queue_t'{3, 1, 2};
    q.rsort() with (item.index);
    ok &= q == int_queue_t'{2, 1, 3};
    a.rsort() with (item.index);
    ok &= a[2] == 1 && a[3] == 9 && a[4] == 5;
    a.sort() with (-item);
    ok &= a[2] == 9 && a[3] == 5 && a[4] == 1;
    if (ok) $display("PASS");
    else $display("FAIL %p %p", q, a);
  end
endmodule
