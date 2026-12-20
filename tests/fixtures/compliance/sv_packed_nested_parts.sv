// fsim: top=sv_packed_nested_parts std=2017
// SPDX-License-Identifier: Apache-2.0
// Part-selects of an element of a packed array that a run-time index
// selects, and constant selects partly outside their dimension: only the
// bits inside the dimension are written, those outside read X (IEEE
// 1800-2017 7.4.1, 7.4.5, 11.5.1). A bit-by-bit model gives every value.
module sv_packed_nested_parts;
  typedef struct packed {
    logic [3:0] head;
    logic [2:0][7:0] rows;
    logic [3:0] tail;
  } record_t;

  class holder;
    logic [3:0][7:0] words[$];
    logic [0:1][0:7] up[2];
  endclass

  logic [3:0][7:0] p, n, d;
  logic [0:3][0:7] a;
  bit [3:0][7:0] b;
  logic [5:2][1:0][3:0] t;
  record_t r;
  logic [7:0] v;
  holder h;
  logic [2:0] unknown;
  int errors;

  // Elements of 8 bits, the last index of each range its lowest bit.
  function automatic logic [31:0] model(logic [31:0] old, int row, int base,
      int count, logic [31:0] value, bit ascending);
    logic [31:0] result;
    result = old;
    if (row >= 0 && row <= 3)
      for (int k = 0; k < count; k++) begin
        automatic int index = base + k;
        if (index >= 0 && index <= 7) begin
          automatic int place = ascending ? (3 - row) * 8 + 7 - index
                                          : row * 8 + index;
          result[place] = value[ascending ? count - 1 - k : k];
        end
      end
    return result;
  endfunction

  function automatic void check(string name, logic [31:0] got,
      logic [31:0] expected, int row, int base);
    if (got !== expected) begin
      errors++;
      $display("%s[%0d][%0d]: %b, expected %b", name, row, base, got, expected);
    end
  endfunction

  function automatic logic [31:0] automatic_part(int row, int base);
    logic [3:0][7:0] local_value;
    local_value = 32'h3c5a_96e1;
    local_value[row][base+:3] = 3'b101;
    return local_value;
  endfunction

  initial begin
    logic [31:0] expected, expected_d, seen;
    for (int row = -1; row <= 4; row++)
      for (int base = -5; base <= 9; base++) begin
        p = 32'h3c5a_96e1;
        expected = model(p, row, base, 4, 4'b0110, 0);
        p[row][base+:4] = 4'b0110;
        check("up", p, expected, row, base);
        p = 32'h3c5a_96e1;
        expected = model(p, row, base - 3, 4, 4'b1010, 0);
        p[row][base-:4] = 4'b1010;
        check("down", p, expected, row, base);
        b = 32'h3c5a_96e1;
        expected = model(b, row, base, 4, 4'b0110, 0);
        b[row][base+:4] = 4'b0110;
        check("bits", b, expected, row, base);
        a = 32'h3c5a_96e1;
        expected = model(a, row, base, 4, 4'b0010, 1);
        a[row][base+:4] = 4'b0010;
        check("ascending", a, expected, row, base);
        check("automatic", automatic_part(row, base),
            model(32'h3c5a_96e1, row, base, 3, 3'b101, 0), row, base);
        // Two nonblocking updates of one element both stay.
        n = 32'h3c5a_96e1;
        d = 32'h3c5a_96e1;
        expected = model(model(n, row, base, 2, 2'b01, 0), row, base + 2, 2,
            2'b11, 0);
        expected_d = model(d, row, base, 4, 4'b0110, 0);
        n[row][base+:2] <= 2'b01;
        n[row][base + 2+:2] <= 2'b11;
        d[row][base+:4] <= #2 4'b0110;
        seen = n;
        #1 check("update", n, expected, row, base);
        check("before", seen, 32'h3c5a_96e1, row, base);
        check("pending", d, 32'h3c5a_96e1, row, base);
        #2 check("delayed", d, expected_d, row, base);
        if (row >= 0 && row <= 2) begin
          r = 32'h3c5a_96e1;
          expected = model(r >> 4, row, base, 4, 4'b0110, 0);
          r.rows[row][base+:4] = 4'b0110;
          check("member", r, {4'h3, expected[23:0], 4'h1}, row, base);
        end
      end

    // An element of three dimensions, and a constant part of it.
    for (int row = 1; row <= 6; row++) begin
      t = 32'h0;
      t[row][1][2:1] = 2'b11;
      check("three", t, row >= 2 && row <= 5 ? 32'h60 << (row - 2) * 8 : 32'h0,
          row, 1);
      t = 32'h0;
      t[row][row - 3+:1] = 4'hf;
      check("element", t,
          row == 3 ? 32'h0000_0f00 : row == 4 ? 32'h00f0_0000 : 32'h0,
          row, row - 3);
    end

    // An unknown index writes nothing.
    p = 32'h3c5a_96e1;
    p[unknown][1+:4] = 4'b0110;
    p[1][unknown+:4] = 4'b0110;
    check("unknown", p, 32'h3c5a_96e1, 0, 0);

    // Constant positions partly outside.
    v = 8'h00; v[9:6] = 4'b1111; check("v[9:6]", v, 8'hc0, 0, 6);
    v = 8'h00; v[6+:4] = 4'b1111; check("v[6+:4]", v, 8'hc0, 0, 6);
    v = 8'h00; v[1-:4] = 4'b1111; check("v[1-:4]", v, 8'h03, 0, 1);
    v = 8'h00; v[12:9] = 4'b1111; check("v[12:9]", v, 8'h00, 0, 9);
    p = '0; p[1][9:6] = 4'b1111; check("p[1][9:6]", p, 32'h0000_c000, 1, 6);
    p = '0; p[1][6+:4] = 4'b1111; check("p[1][6+:4]", p, 32'h0000_c000, 1, 6);
    p = '1; v = '1;
    check("read v", {28'h0, v[9:6]}, {28'h0, 4'bxx11}, 0, 6);
    check("read p", {28'h0, p[1][9:6]}, {28'h0, 4'bxx11}, 1, 6);
    check("read p up", {28'h0, p[1][6+:4]}, {28'h0, 4'bxx11}, 1, 6);
    check("read p bit", {31'h0, p[1][8]}, {31'h0, 1'bx}, 1, 8);

    // Elements of containers an object holds.
    h = new;
    h.words.push_back(32'h0);
    for (int base = 5; base <= 9; base++) begin
      h.words[0] = 32'h3c5a_96e1;
      h.words[0][1][base] = 1'b1;
      check("held bit", h.words[0],
          model(32'h3c5a_96e1, 1, base, 1, 1'b1, 0), 1, base);
      h.words[0] = 32'h3c5a_96e1;
      h.words[0][base - 5][base+:4] = 4'b0110;
      check("held part", h.words[0],
          model(32'h3c5a_96e1, base - 5, base, 4, 4'b0110, 0), base - 5, base);
      h.up[1] = 16'h96e1;
      h.up[1][0][base] = 1'b0;
      check("held up", {16'h0, h.up[1]},
          base <= 7 ? 32'h96e1 & ~(32'h8000 >> base) : 32'h96e1, 0, base);
      seen = h.words[0];
      check("held read", {31'h0, h.words[0][0][base]},
          {31'h0, base <= 7 ? seen[base] : 1'bx}, 0, base);
    end
    if (errors == 0) $display("PASS");
    else $display("FAIL: %0d", errors);
    $finish;
  end
endmodule
