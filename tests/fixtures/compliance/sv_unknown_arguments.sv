// fsim: top=sv_unknown_arguments std=2017
// SPDX-License-Identifier: Apache-2.0
// An argument of a two-state type takes 0 for the x and z bits of its actual: array sizes,
// characters, semaphore and mailbox counts and associative-array keys (IEEE 1800-2017 6.3.1,
// 6.16.2, 7.5.1, 7.8.6, 7.9.2, 15.3, 15.4, 18.13.2).
module sv_unknown_arguments;
  logic [2:0] x = 3'bx01;  // reads 1 where two-state
  logic [7:0] character = 8'b01x0_0001;  // reads "A"
  int failures = 0;
  int dynamic[];
  int by_int[int];
  int by_logic[logic [2:0]];
  string text = "abc";
  mailbox #(int) box;
  semaphore keys;
  int fd;

  class holder;
    int by_int[int];
    int dynamic[];
  endclass
  holder h = new;

  function automatic void check(logic [31:0] actual, int expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %0d, expected %0d", what, actual, expected);
    end
  endfunction

  initial begin
    dynamic = new[x];
    check(dynamic.size(), 1, "array size");
    dynamic[0] = 7;
    dynamic = new[x + 1](dynamic);
    check(dynamic.size(), 0, "size of an unknown sum");
    h.dynamic = new[x];
    check(h.dynamic.size(), 1, "size of a class property");
    text.putc(1, character);
    if (text != "aAc") begin
      failures++;
      $display("FAIL putc %s", text);
    end
    text[2] = character;
    text[0] = 8'hxx;
    if (text != "aAA") begin
      failures++;
      $display("FAIL characters %s", text);
    end
    text.realtoa(x);
    if (text.atoreal() != 1.0) begin
      failures++;
      $display("FAIL realtoa %s", text);
    end
    by_int[1] = 5;
    check(by_int.exists(x), 1, "exists, two-state key");
    by_int.delete(x);
    check(by_int.num(), 0, "delete, two-state key");
    by_logic[1] = 5;
    check(by_logic.exists(x), 0, "exists, four-state key");
    by_logic.delete(x);
    check(by_logic.num(), 1, "delete, four-state key");
    h.by_int[1] = 5;
    check(h.by_int.exists(x), 1, "exists, class property");
    h.by_int.delete(x);
    check(h.by_int.num(), 0, "delete, class property");
    check($urandom_range(x, x), 1, "random range");
    box = new(x);
    check(box.try_put(3), 1, "first message");
    check(box.try_put(4), 0, "second message");
    keys = new(x);
    check(keys.try_get(x), 1, "key taken");
    check(keys.try_get(), 0, "no key left");
    keys.put(x);
    check(keys.try_get(1), 1, "key returned");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
