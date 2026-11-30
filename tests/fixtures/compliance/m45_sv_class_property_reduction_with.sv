// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.12.3: a reduction with a with clause reduces the with
// expression's values, with its type, the iterator an element: of a
// container property of an object (`p.q.sum() with (...)`, in a class
// method too) as of an array named directly (F-K-SV78). For q = {100, 31}
// of byte: `item - 8'sd1` is a signed byte (99 + 30 = 129 -> -127),
// `int'(item)` an int (131), `item > 50` one bit (1 + 0 = 1).
// Vivado xsim 2025.2.1 agrees on the `item > 50` lines and on
// `mq.sum() with (int'(item))`; it prints 129 for both `item - 8'sd1` lines
// (the context's width, not the with expression's type 7.12.3 names) and 0
// for `p.q.sum() with (int'(item))`, rejects `xor()` and `product()` with a
// with clause on a queue (XSIM 43-3980), and its kernel stops on
// `sum(x) with (int'(x) * 2)` and on `p.total()`.
class P;
  byte q[$];
  function int total();
    return q.sum() with (int'(item));
  endfunction
  function int over();
    return q.sum() with (item > 50);
  endfunction
endclass
module top;
  byte mq[$];
  P p;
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
    check("mq with (item - 8'sd1)", mq.sum() with (item - 8'sd1), -127);
    check("p.q with (item - 8'sd1)", p.q.sum() with (item - 8'sd1), -127);
    check("mq with (int'(item))", mq.sum() with (int'(item)), 131);
    check("p.q with (int'(item))", p.q.sum() with (int'(item)), 131);
    check("mq with (item > 50)", mq.sum() with (item > 50), 1);
    check("p.q with (item > 50)", p.q.sum() with (item > 50), 1);
    check("p.q sum(x) with (int'(x) * 2)",
          p.q.sum(x) with (int'(x) * 2), 262);
    check("p.q xor with (item + 8'sd1)", p.q.xor() with (item + 8'sd1), 69);
    check("p.q product with (int'(item))",
          p.q.product() with (int'(item)), 3100);
    check("p.total()", p.total(), 131);
    check("p.over()", p.over(), 1);
    if (errors == 0) $display("PASS");
  end
endmodule
