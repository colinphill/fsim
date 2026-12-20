// fsim: top=sv_aggregate_array_rows std=2017
// SPDX-License-Identifier: Apache-2.0
// Elements and rows of arrays of unpacked structures and strings with more
// than one dimension (IEEE 1800-2017 7.4.5, 7.6, 10.9.1, 10.4.2).
module sv_aggregate_array_rows;
  typedef struct { int x; int y; } pair_t;
  typedef struct { int n; string s; pair_t in; int arr[2]; } record_t;
  pair_t grid[2][3], copy[2][3], cube[2][2][2];
  pair_t row[3];
  pair_t down[2:0];
  record_t records[2][3], record_row[3];
  string names[2][2], name_row[2];
  int numbers[2][3], number_row[3];
  int i = 1, j = 2, failures;
  function automatic void check(string what, int got, int expected);
    if (got != expected) begin
      $display("%s: got %0d, expected %0d", what, got, expected);
      failures++;
    end
  endfunction
  function automatic int total(pair_t r[3]);
    return r[0].x + 10 * r[1].x + 100 * r[2].x;
  endfunction
  initial begin
    // One element takes a pattern.
    grid[i][j] = '{3, 4};
    check("pattern", grid[1][2].y, 4);
    check("other element", grid[0][2].y, 0);
    records[1][2] = '{1, "z", '{2, 3}, '{4, 5}};
    check("nested pattern", records[1][2].in.y + records[1][2].arr[1], 8);
    check("string member", records[1][2].s == "z", 1);
    cube[1][0][1] = '{5, 6};
    cube[0][1][1] = cube[1][0][1];
    check("three dimensions", cube[0][1][1].y, 6);
    // A whole row.
    row[0].x = 1; row[1].x = 2; row[2].x = 3;
    grid[0] = row;
    check("row written", grid[0][1].x, 2);
    check("row kept", grid[1][2].y, 4);
    row = grid[1];
    check("row read", row[2].y, 4);
    check("row read first", row[0].x, 0);
    copy[i] = grid[0];
    check("row to row", total(copy[1]), 321);
    check("row actual", total(grid[0]), 321);
    down = grid[0];
    check("other bounds", down[2].x + 10 * down[0].x, 31);
    grid[1] = '{'{7, 1}, '{8, 2}, '{9, 3}};
    check("row pattern", total(grid[1]), 987);
    record_row = records[1];
    check("record row", record_row[2].arr[0], 4);
    records[0] = record_row;
    check("record row string", records[0][2].s == "z", 1);
    names[1] = '{"a", "b"};
    name_row = names[1];
    names[0] = name_row;
    check("strings", names[0][1] == "b" && name_row[0] == "a", 1);
    // In the nonblocking region.
    copy[0] <= grid[1];
    copy[1] <= '{'{1, 1}, '{1, 1}, '{2, 1}};
    names[1] <= '{"c", "d"};
    records[1] <= record_row;
    numbers[i] <= '{4, 5, 6};
    check("before", total(copy[0]), 0);
    #1;
    number_row <= numbers[1];
    check("nonblocking row", total(copy[0]), 987);
    check("nonblocking pattern", total(copy[1]), 211);
    check("nonblocking strings", names[1][0] == "c" && names[1][1] == "d", 1);
    check("nonblocking numbers", numbers[1][2], 6);
    #1;
    check("nonblocking number row", number_row[0] + number_row[2], 10);
    if (failures == 0) $display("PASS");
    else $fatal(1, "%0d failures", failures);
  end
endmodule
