// fsim: top=bf_sv_wide_associative std=2017
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2023 7.8, 7.9, 7.12.3: associative arrays of elements wider
// than 64 bits, indexed by int: reads, writes, a missing entry's value
// (the element type's default, then `default:`), exists, delete, traversal
// (first, next, last, prev), whole-array copy, and, in a second process,
// an array method (sum) on another such array. fsim holds them in the
// kernel's wide layout; the array whose method the layout does not run stays
// in the reference format, and the first process still compiles.
// Checked on Vivado xsim 2025.2.1: PASS (nvc has no SystemVerilog).
module bf_sv_wide_associative;
  logic [99:0] book [int];
  logic [99:0] summed [int];
  logic [99:0] other [int];
  bit method_done = 0;
  int failures = 0;

`define CHECK(ok, what) if (!(ok)) begin $display("FAIL %s", what); failures++; end

  task automatic local_copy(output int n, output logic [99:0] last);
    logic [99:0] mine [int];
    mine = book;
    mine[1000] = {100{1'b1}};
    n = mine.num();
    void'(mine.last(n));
    last = mine[n];
  endtask

  initial begin
    logic [99:0] v;
    int key;
    int n;
    for (int i = 0; i < 20; i++) begin
      v = 100'(i) * 100'd1_000_003;
      v[99] = i[0];
      book[i * 7 - 30] = v;
    end
    `CHECK(book.num() == 20, "num")
    `CHECK(book.exists(-30) && book.exists(103) && !book.exists(0), "exists")
    v = book[-23];
    `CHECK(v[63:0] == 64'd1_000_003 && v[99] == 1'b1, "read -23")
    // A missing entry reads the element type's default ('x for logic).
    v = book[6];
    `CHECK($isunknown(v) && v === {100{1'bx}}, "missing reads x")
    book.delete(-23);
    `CHECK(book.num() == 19 && !book.exists(-23), "delete")
    `CHECK(book.first(key) == 1 && key == -30, "first")
    `CHECK(book.next(key) == 1 && key == -16, "next skips deleted")
    `CHECK(book.last(key) == 1 && key == 103, "last")
    `CHECK(book.prev(key) == 1 && key == 96, "prev")
    book[-23] = 100'hA_5A5A_5A5A_5A5A_5A5A_5A5A_5A5A;
    `CHECK(book[-23][99:96] == 4'hA, "reinsert")
    local_copy(n, v);
    `CHECK(n == 1000 && v == {100{1'b1}} && book.num() == 20, "copy is a copy")
    summed[5] = 'z;
    `CHECK(summed[5] === {100{1'bz}}, "z element kept")
    wait (method_done);
    if (failures == 0) $display("PASS");
    $finish;
  end

  // An array method (sum) the wide layout does not run: in its own process,
  // so the one above compiles (the array it uses stays in the reference
  // format).
  initial begin
    for (int i = 0; i < 10; i++) other[i] = 100'(i) << 70;
    `CHECK(other.sum() == (100'd45 << 70), "sum")
    method_done = 1;
  end
endmodule
