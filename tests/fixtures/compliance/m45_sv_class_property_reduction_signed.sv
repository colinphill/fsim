// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.12.3, 11.8.1: an array reduction without a with clause
// has the element type, so `sum()` of a `byte` queue is a signed byte, of a
// container property of an object (`p.q.sum()`) as of an array named
// directly (F-K-SV69). A with clause whose expression is the iterator has
// the element type too. Vivado xsim 2025.2.1 agrees on every check but the
// two `with (item)` comparisons, where it prints 0; its xelab crashes on the
// `$bits` and `product()` lines, which 7.12.3 decides (an 8-bit result,
// 3100 mod 256 = 28).
class P;
  byte q[$];
endclass
module top;
  byte mq[$];
  P p;
  int i;
  int errors;
  task check(string what, int got, int expected);
    if (got != expected) begin
      $display("FAIL %s: %0d, expected %0d", what, got, expected);
      errors++;
    end
  endtask
  initial begin
    p = new;
    mq = '{100, 31};
    p.q = '{100, 31};
    check("mq.sum()", mq.sum(), -125);
    check("p.q.sum()", p.q.sum(), -125);
    check("mq.sum() < 0", mq.sum() < 0, 1);
    check("p.q.sum() < 0", p.q.sum() < 0, 1);
    i = p.q.sum();
    check("i = p.q.sum()", i, -125);
    check("$bits(p.q.sum())", $bits(p.q.sum()), 8);
    check("p.q.product()", p.q.product(), 28);
    check("mq with (item) < 0", (mq.sum() with (item)) < 0, 1);
    check("p.q with (item) < 0", (p.q.sum() with (item)) < 0, 1);
    if ($sformatf("%0d", p.q.sum()) != "-125") begin
      $display("FAIL %%0d of p.q.sum()");
      errors++;
    end
    if (errors == 0) $display("PASS");
  end
endmodule
