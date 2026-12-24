// fsim: top=sv_package_scoped_class_names top=sv_package_timescale_and_returns top=sv_package_unknown_integral_constant_batch58 top=sv_packed_dimension_limits top=sv_packed_multidim top=sv_packed_nested_parts top=sv_packed_struct_mixed_state_init top=sv_packed_struct_mixed_state_read top=sv_parameter_types top=sv_parenthesized_size_cast_batch56 top=sv_pattern_default_nested_packed top=sv_pattern_initializers top=sv_patterns_and_aggregates top=sv_port_width_mismatch top=top top=sv_property_kinds_checked top=sv_queue_pop_result_type top=sv_randsequence top=top_c1 top=sv_real_to_time_assignment_batch58 top=sv_type_matching std=2017
// SPDX-License-Identifier: Apache-2.0
// Topic file: 21 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== sv_package_scoped_class_names ====
// IEEE 1800-2017 26.3, 8.25, 6.18, 8.7: classes, specializations and class
// typedefs of a package named through the package, without an import, in
// declarations constructed by `new` and as type actuals; and a forward class
// typedef completed by a typedef in a module.
package sv_package_scoped_class_names_p;
  class item;
    int x = 4;
  endclass
  class big_item;
    int x = 40;
  endclass
  class pool #(type T = item);
    T kept;
    function new(); kept = new; endfunction
    static function int size(); T t; t = new; return t.x; endfunction
  endclass
  typedef pool #(big_item) pool_t;
  typedef pool_t again_t;
  typedef item item_t;
endpackage
module sv_package_scoped_class_names;
  typedef class later_t;
  class node;
    later_t link;
  endclass
  typedef sv_package_scoped_class_names_p::pool
      #(sv_package_scoped_class_names_p::big_item) later_t;
  sv_package_scoped_class_names_p::pool_t typedefd = new;
  sv_package_scoped_class_names_p::again_t again = new;
  sv_package_scoped_class_names_p::item_t single = new;
  sv_package_scoped_class_names_p::pool
      #(sv_package_scoped_class_names_p::big_item) written = new;
  sv_package_scoped_class_names_p::pool
      #(.T(sv_package_scoped_class_names_p::item)) named = new;
  later_t completed = new;
  int failures;
  function automatic void check(string what, int got, int want);
    if (got != want) begin
      failures++;
      $display("%s: %0d, not %0d", what, got, want);
    end
  endfunction
  initial begin
    automatic sv_package_scoped_class_names_p::pool
        #(sv_package_scoped_class_names_p::item) inner = new;
    automatic node n = new;
    n.link = completed;
    check("typedef", typedefd.kept.x, 40);
    check("typedef of a typedef", again.kept.x, 40);
    check("class typedef", single.x, 4);
    check("written", written.kept.x, 40);
    check("named", named.kept.x, 4);
    check("block", inner.kept.x, 4);
    check("forward", n.link.kept.x, 40);
    check("same type", written == typedefd, 0);
    written = typedefd;
    check("assigned", written == typedefd, 1);
    check("static", sv_package_scoped_class_names_p::pool
        #(sv_package_scoped_class_names_p::big_item)::size(), 40);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_package_timescale_and_returns ====
// IEEE 1800-2017 3.14.2: a subroutine declared in a package uses the
// package's time unit for $time, not the caller's.
// 13.4.1 and 6.12.2: a return value converts to the function's declared
// type, rounding a real to the nearest integer.
package sv_package_timescale_pkg;
  timeunit 100ps / 10ps;
  task automatic stamp(output longint t);
    #5ns t = $time;
  endtask
endpackage

module sv_package_timescale_and_returns;
  timeunit 1ns / 1ps;
  function automatic int rounded(input real value);
    return value;
  endfunction
  function automatic logic [7:0] wrapped();
    return -2.5;
  endfunction
  function automatic real widened(input int value);
    return value;
  endfunction
  longint stamped, caller;
  int failures;
  initial begin
    sv_package_timescale_pkg::stamp(stamped);
    caller = $time;
    if (stamped != 50 || caller != 5) failures++;
    if (rounded(2.6) != 3 || rounded(-1.5) != -2) failures++;
    if (wrapped() != 8'd253) failures++;
    if (widened(7) != 7.0) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d %0d %0d", failures, stamped, caller);
  end
endmodule


// ==== sv_package_unknown_integral_constant_batch58 ====
// A package localparam can be a constant four-state value even when an
// integral-only evaluator cannot return an int64 result.
package sv_package_unknown_integral_constant_pkg;
  parameter p1 = 1;
  localparam p2 = p1 + 'bx;
endpackage

module sv_package_unknown_integral_constant_batch58;
  import sv_package_unknown_integral_constant_pkg::p2;

  initial begin
    if ((^p2) !== 1'bx) $fatal(1, "package X constant was not preserved");
    $display("PASS");
    $finish;
  end
endmodule


// ==== sv_packed_dimension_limits ====
// A select past the limits of an inner packed dimension or member: a write
// changes only the bits inside them and a read gives x for the others (IEEE
// 1800-2017 7.4.5, 11.5.1), whatever holds the value: a variable, or an
// element of a queue, of a fixed array, of an associative array or of a
// queue of a class. A packed member of such an element has its own width and
// signedness (7.2.1, 11.8.1).
module sv_packed_dimension_limits;
  typedef struct packed { logic [3:0] a; logic [11:0] b; logic [3:0] c; } s_t;
  typedef struct packed { logic signed [7:0] s; logic [7:0] u; } m_t;
  class holder;
    s_t q[$];
    m_t m[$];
  endclass
  logic [3:0][7:0] p, n, pq[$], pf[2], pm[int];
  logic [1:0][1:0][3:0] t;
  s_t q[$], f[2];
  m_t mq[$];
  holder h;
  int i, j, failures;

  task check(input string what, input logic [63:0] got, expected);
    if (got !== expected) begin
      failures++;
      $display("%s %h instead of %h", what, got, expected);
    end
  endtask

  task clear();
    p = 0; n = 0; pq[0] = 0; pf[0] = 0; pf[1] = 0; pm[3] = 0;
    q[0] = 0; f[0] = 0; t = 0;
  endtask

  initial begin
    h = new;
    h.q.push_back(0); pq.push_back(0); q.push_back(0);
    clear();
    // A bit past the inner dimension.
    i = 9; j = 1;
    p[1][i] = 1; pq[0][1][i] = 1; pf[0][1][i] = 1; pm[3][1][i] = 1;
    p[j][i] = 1; pq[0][j][i] = 1; pf[0][j][i] = 1; pm[3][j][i] = 1;
    n[j][i] <= 1; pf[1][j][i] <= 1;
    #1;
    check("bit p", p, 0); check("bit n", n, 0);
    check("bit pq", pq[0], 0); check("bit pf", pf[0], 0);
    check("bit pf1", pf[1], 0); check("bit pm", pm[3], 0);
    // A part that crosses the upper limit.
    i = 6;
    p[1][i+:4] = 4'hf; pq[0][1][i+:4] = 4'hf; pf[0][1][i+:4] = 4'hf;
    pm[3][1][i+:4] = 4'hf;
    check("part p", p, 'hc000); check("part pq", pq[0], 'hc000);
    check("part pf", pf[0], 'hc000); check("part pm", pm[3], 'hc000);
    // A part of a member that crosses its upper, then its lower limit.
    i = 10;
    q[0].b[i+:4] = 4'hf; f[0].b[i+:4] = 4'hf;
    check("member q", q[0], 'h0c000); check("member f", f[0], 'h0c000);
    clear();
    i = 1;
    q[0].b[i-:4] = 4'hf; f[0].b[i-:4] = 4'hf;
    check("low q", q[0], 'h00030); check("low f", f[0], 'h00030);
    // Reads.
    p = '1; pq[0] = '1; pf[0] = '1; pm[3] = '1; q[0] = '1; f[0] = '1;
    h.q[0] = '1;
    i = 9;
    check("read p", p[1][i], 1'bx); check("read pq", pq[0][1][i], 1'bx);
    check("read pf", pf[0][1][i], 1'bx); check("read pm", pm[3][1][i], 1'bx);
    i = 6;
    check("range p", p[1][i+:4], 4'bxx11);
    check("range pq", pq[0][1][i+:4], 4'bxx11);
    check("range pf", pf[0][1][i+:4], 4'bxx11);
    check("range pm", pm[3][1][i+:4], 4'bxx11);
    i = 10;
    check("range q", q[0].b[i+:4], 4'bxx11);
    check("range f", f[0].b[i+:4], 4'bxx11);
    check("range h", h.q[0].b[i+:4], 4'bxx11);
    i = -1;
    check("below p", p[1][i+:4], 4'b111x);
    check("below pq", pq[0][1][i+:4], 4'b111x);
    i = 4;
    check("outer p", p[i][1], 1'bx); check("outer pq", pq[0][i][1], 1'bx);
    // The last of three dimensions, and the middle one.
    t = 0; i = 1; t[1][0][i] = 1; check("last", t, 'h0200);
    t = 0; j = 1; t[0][j][3] = 1; check("middle", t, 'h0080);
    t = 0; j = 2; t[1][j][0] = 1; check("middle out", t, 0);
    // A member of an element by its own width and sign.
    mq.push_back(16'hf4ff); h.m.push_back(16'hf4ff);
    check("bits", $bits(h.q[0].b), 12);
    check("signed q", 64'(mq[0].s), -64'd12);
    check("signed h", 64'(h.m[0].s), -64'd12);
    check("unsigned h", 64'(h.m[0].u), 64'd255);
    check("compare", h.m[0].s < 0, 1);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_packed_multidim ====
// IEEE 1800-2017 7.4.5: element, range and indexed part-selects of the
// outer dimension of a multidimensional packed array select whole elements;
// an element can itself be part-selected. Reads and writes, constant and
// dynamic indices, blocking, nonblocking and continuous assignments.
module sv_packed_multidim;
  logic [3:0][7:0] w;
  logic [3:0][7:0] n;
  logic [2:0][1:0] in;
  logic [1:0][1:0] out;
  wire [1:0][3:0] c;
  logic [3:0] p = 4'h9, q = 4'h6;
  assign c[1] = p;
  assign c[0] = q;

  initial begin
    static int failures = 0;
    int i;
    logic [1:0] j;
    w = 32'h44332211;
    if (w[2] !== 8'h33 || w[3-:2] !== 16'h4433 || w[0+:3] !== 24'h332211
        || w[2:1] !== 16'h3322 || w[1][3:0] !== 4'h2) failures++;
    i = 1;
    j = 2'd3;
    if (w[i] !== 8'h22 || w[j] !== 8'h44) failures++;
    in = 6'b11_10_01;
    out = in[2-:2];
    if (out !== 4'b1110) failures++;
    w[2] = 8'haa;
    i = 3;
    w[i] = 8'hbb;
    w[1][3:0] = 4'h5;
    if (w !== 32'hbbaa2511) failures++;
    w[1:0] = 16'hcdef;
    if (w !== 32'hbbaacdef) failures++;
    n = '0;
    n[i] <= 8'h77;
    n[0+:2] <= 16'h1234;
    #1;
    if (n !== 32'h77001234 || c !== 8'h96) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_packed_nested_parts ====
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


// ==== sv_packed_struct_mixed_state_init ====
// IEEE 1800-2023 7.2.1, 6.8 Table 6-7: a packed structure with any 4-state
// member is 4-state as a whole; a static variable of it starts all x, its
// 2-state members included (a 2-state member reads that x as 0). One whose
// members are all 2-state starts all 0. Values verified on Vivado xsim
// 2025.2.1.
module sv_packed_struct_mixed_state_init;
  typedef struct packed { bit [3:0] b; logic [3:0] l; } mix_t;
  typedef struct packed { int i; byte y; } two_t;
  typedef struct packed { mix_t m; bit z; } nest_t;
  typedef union packed { bit [7:0] b; logic [7:0] l; } un_t;
  mix_t m;
  two_t t;
  nest_t n;
  un_t u;
  mix_t ma [2];
  initial begin
    if (m !== 8'bxxxxxxxx) $fatal(1, "A %b", m);
    if (m.b !== 4'b0000 || m.l !== 4'bxxxx) $fatal(1, "B %b %b", m.b, m.l);
    if (t !== 40'h0) $fatal(1, "C %h", t);
    if (n !== 9'bxxxxxxxxx) $fatal(1, "D %b", n);
    if (u !== 8'bxxxxxxxx) $fatal(1, "E %b", u);
    if (ma[1] !== 8'bxxxxxxxx) $fatal(1, "F %b", ma[1]);
    $display("PASS");
  end
endmodule


// ==== sv_packed_struct_mixed_state_read ====
// IEEE 1800-2023 7.2.1: a packed structure with any 4-state member is a
// 4-state vector as a whole; reading one of its 2-state members converts
// the stored bits from 4-state to 2-state (x and z read as 0), and writing
// one converts from 2-state to 4-state. Values verified on Vivado xsim
// 2025.2.1.
module sv_packed_struct_mixed_state_read;
  typedef struct packed { bit [3:0] b; logic [3:0] l; } mix_t;
  typedef struct packed { mix_t m; bit z; } nest_t;
  mix_t m;
  nest_t n;
  bit [3:0] r;
  logic [3:0] q;
  initial begin
    m = 'x;
    if (m !== 8'bxxxxxxxx)
      $fatal(1, "whole value: %b", m);
    if (m.b !== 4'b0000 || m.l !== 4'bxxxx)
      $fatal(1, "member reads: %b %b", m.b, m.l);
    r = m.b;
    q = m.b;
    if (r !== 4'b0000 || q !== 4'b0000)
      $fatal(1, "2-state member assigned: %b %b", r, q);
    if (m.b + 4'd0 !== 4'b0000)
      $fatal(1, "2-state member operand: %b", m.b + 4'd0);
    m.b = 4'b1010;
    if (m !== 8'b1010xxxx)
      $fatal(1, "2-state member written: %b", m);
    n = 'x;
    if (n.m.b !== 4'b0000 || n.z !== 1'b0 || n.m.l !== 4'bxxxx)
      $fatal(1, "nested member reads: %b %b %b", n.m.b, n.z, n.m.l);
    $display("PASS");
  end
endmodule


// ==== sv_parameter_types ====
// IEEE 1800-2017 6.20.2: a value parameter without a type or range takes
// the width and signedness of its value; with a range it has that range and
// its value converts to it. 5.7.1: an unsized based literal is 32 bits and
// an unbased unsized literal is one bit when self-determined.
module sv_parameter_types;
  parameter [3:0] P = 5;
  parameter Q = 3'd5;
  parameter R = 'b1;
  parameter S = '1;
  localparam [7:0] L = 300;
  localparam [15:0] W = 8'd7;
  localparam integer TWENTYONE = 21;
  typedef struct packed {
    logic [2:0] foo;
    logic [2:0] bar;
  } pair_t;
  pair_t pair;
  assign pair = '{foo: TWENTYONE % 8 + 1, bar: (TWENTYONE / 8) + 1};

  initial begin
    static int failures = 0;
    logic [15:0] widened;
    if ($bits(P) != 4 || P != 5) failures++;
    if ($bits(Q) != 3 || Q != 5 || Q < 0) failures++;
    if ($bits(R) != 32 || R != 1) failures++;
    if ($bits(S) != 1 || S != 1) failures++;
    if ($bits(L) != 8 || L != 44) failures++;
    widened = L + 16'd1;
    if (widened != 45) failures++;
    if ($bits(W) != 16 || W != 7) failures++;
    #1;
    if (pair != 6'b110_011) failures++;
    if (failures == 0) $display("PASS");
    else $display("FAIL %0d", failures);
  end
endmodule


// ==== sv_parenthesized_size_cast_batch56 ====
// IEEE 1800-2017 6.24.1: a parenthesized constant expression may size a cast.
module sv_parenthesized_size_cast_batch56;
  parameter int TOP_W = 8;

  logic [TOP_W*8-1:0] all_ones;
  logic [TOP_W*4-1:0] padded_value;
  logic signed [7:0] signed_input;
  logic signed [TOP_W*2-1:0] signed_result;
  bit [7:0] two_state_input;
  bit [TOP_W*2-1:0] two_state_result;
  logic [7:0] four_state_input;
  logic [TOP_W*2-1:0] four_state_result;
  logic [63:0] function_sized;
  localparam logic [7:0] constant_inner = (3)'(17);
  localparam logic [7:0] constant_nested = (8)'((3)'(17));

  function automatic int constant_size(input int value);
    constant_size = value * 8;
  endfunction

  initial begin
    all_ones = (TOP_W * 8)'('1);
    padded_value = (TOP_W * 4)'(8'h12);
    signed_input = -8'sd2;
    signed_result = (TOP_W * 2)'(signed_input);
    two_state_input = 8'h12;
    two_state_result = (TOP_W * 2)'(two_state_input);
    four_state_input = 8'h0x;
    four_state_result = (TOP_W * 2)'(four_state_input);
    function_sized = (constant_size(TOP_W))'('1);
    if (all_ones !== 64'hffff_ffff_ffff_ffff)
      $fatal(1, "parenthesized size cast of unbased unsized literal");
    if (padded_value !== 32'h0000_0012)
      $fatal(1, "parenthesized size cast of ordinary operand");
    if (signed_result !== -16'sd2)
      $fatal(1, "signed operand size cast");
    if (two_state_result !== 16'h0012)
      $fatal(1, "two-state operand size cast");
    if (four_state_result[0] !== 1'bx)
      $fatal(1, "four-state operand size cast");
    if (function_sized !== 64'hffff_ffff_ffff_ffff)
      $fatal(1, "constant-function size cast");
    if (constant_inner !== 8'h01)
      $fatal(1, "constant initializer applies inner size cast");
    if (constant_nested !== 8'h01)
      $fatal(1, "nested constant initializer preserves inner size");
    $display("PASS");
  end
endmodule


// ==== sv_pattern_default_nested_packed ====
// IEEE 1800-2023 10.9.2: default:value applies the type and default keys
// recursively to an unmatched member of a structure type, packed ones
// included, and to the elements of an unmatched array member by the array
// rules (10.9.1); it is assigned whole only to a simple bit vector, a
// member whose type matches the value's self-determined type, or a member
// that is no array or structure. Values verified on Vivado xsim 2025.2.1.
module sv_pattern_default_nested_packed;
  typedef struct packed { logic [1:0] a; logic [3:0] b; } in_t;
  typedef struct packed { in_t i; logic [4:0] c; } out_t;
  typedef struct packed { logic [1:0][3:0] m; logic c; } pa_t;
  out_t o;
  pa_t pm;
  out_t oi = '{default: 2};
  initial begin
    o = '{default: 2};
    if (o.i.a !== 2'd2 || o.i.b !== 4'd2 || o.c !== 5'd2)
      $fatal(1, "default not applied to the packed structure member: %0d%0d%0d", o.i.a, o.i.b, o.c);
    o = '{c: 1, default: 2};
    if (o.i.a !== 2'd2 || o.i.b !== 4'd2 || o.c !== 5'd1)
      $fatal(1, "default with a member key: %0d%0d%0d", o.i.a, o.i.b, o.c);
    pm = '{default: 1};
    if (pm.m !== 8'h11 || pm.c !== 1'b1)
      $fatal(1, "default not applied to the packed array elements: %h %0d", pm.m, pm.c);
    o = '{i: in_t'(6'h3f), default: 2};
    if (o.i.a !== 2'd3 || o.i.b !== 4'd15 || o.c !== 5'd2)
      $fatal(1, "member key with default: %0d%0d%0d", o.i.a, o.i.b, o.c);
    o = '{default: in_t'(6'h25)};
    if (o.i.a !== 2'd2 || o.i.b !== 4'd5 || o.c !== 5'd5)
      $fatal(1, "default of the member's own type: %0d%0d%0d", o.i.a, o.i.b, o.c);
    #1;
    if (oi.i.a !== 2'd2 || oi.i.b !== 4'd2 || oi.c !== 5'd2)
      $fatal(1, "default in a variable initializer: %0d%0d%0d", oi.i.a, oi.i.b, oi.c);
    $display("PASS");
  end
endmodule


// ==== sv_pattern_initializers ====
// The items of an assignment pattern convert to the member and element types of the type it
// takes from its context, at every level, also where the value is an elaboration constant: the
// initializers of arrays, queues, parameters and package variables (IEEE 1800-2017 10.9).
package pattern_initializers_pk;
  typedef struct packed { int a; logic [7:0] l; } p;
  typedef struct packed { p x; logic [3:0] n; } nested_p;
  typedef struct { int a; p b; } u;
  typedef struct { int a; string s; } text_u;
  typedef p array_t [2];
  typedef p queue_t [$];
  p pk_array[2] = '{'{1, 2}, '{3, 4}};
  p pk_queue[$] = '{'{1, 2}, '{default: 3}};
  u pk_records[$] = '{'{1, '{2, 3}}};
endpackage

module sv_pattern_initializers;
  import pattern_initializers_pk::*;
  localparam p one = '{1, 2};
  localparam p cast = p'{1, 2};
  localparam logic [39:0] cast_vector = p'{1, 2};
  localparam p parameter_array[2] = '{'{1, 2}, '{3, 4}};
  p fixed[2] = '{'{1, 2}, '{3, 4}};
  p by_index[2] = '{1: '{1, 2}, 0: '{3, 4}};
  int signed_by_index[2] = '{1: 8'shff, 0: 8'hff};
  p keyed_rows[2][1:0] = '{1: '{0: '{1, 2}, 1: '{3, 4}}, 0: '{default: '{5, 6}}};
  int keyed_table[2][2] = '{1: '{7, 8}, default: 9};
  p defaults[3] = '{default: '{1, 2}};
  p casts[2] = '{p'{1, 2}, p'{l: 3, a: 4}};
  p selected[2] = '{one.l == 2 ? '{1, 2} : '{3, 4}, '{default: 5}};
  p repeated[4] = '{4{'{1, 2}}};
  p two[2][2] = '{'{'{1, 2}, '{3, 4}}, '{'{5, 6}, '{7, 8}}};
  p dynamic[] = '{'{1, 2}, '{3, 4}};
  p queue[$] = '{'{1, 2}, '{3, 4}};
  p concatenated[$] = {p'{1, 2}, p'{3, 4}};
  p keyed[int] = '{7: '{1, 2}};
  nested_p nested[$] = '{'{'{1, 2}, 3}};
  array_t named_array = '{'{1, 2}, '{3, 4}};
  queue_t named_queue = '{'{1, 2}};
  logic [1:0][7:0] bytes[2] = '{'{1, 2}, '{default: 3}};
  logic [1:0][1:0][7:0] deep = '{'{1, 2}, '{3, 4}};
  p [1:0] packed_array = '{'{1, 2}, '{3, 4}};
  u records[2] = '{'{1, '{2, 3}}, '{4, '{l: 5, a: 6}}};
  u record_queue[$] = '{'{1, '{2, 3}}, '{4, '{5, 6}}};
  u record_map[string] = '{"k": '{1, '{2, 3}}};
  text_u texts[$] = '{'{1, "x"}, '{3, "yz"}};
  int failures = 0;

  function automatic void check(logic [79:0] actual, logic [79:0] expected, string what);
    if (actual !== expected) begin
      failures++;
      $display("FAIL %s: %h, expected %h", what, actual, expected);
    end
  endfunction

  function automatic void statics();
    static p kept[2] = '{'{1, 2}, '{3, 4}};
    check(kept[1], 40'h0000000304, "static variable");
  endfunction

  class holder;
    static p shared[2] = '{'{1, 2}, '{3, 4}};
    p own[2] = '{'{1, 2}, '{3, 4}};
  endclass
  holder h = new;

  initial begin
    check(one, 40'h0000000102, "parameter");
    check(cast, 40'h0000000102, "cast");
    check(cast_vector, 40'h0000000102, "cast to a vector");
    check(parameter_array[1], 40'h0000000304, "array parameter");
    check(fixed[0], 40'h0000000102, "array");
    check(by_index[1], 40'h0000000102, "array by index");
    check(signed_by_index[1], -1, "signed value by index");
    check(signed_by_index[0], 255, "unsigned value by index");
    check(keyed_rows[1][0], 40'h0000000102, "row by index");
    check(keyed_rows[1][1], 40'h0000000304, "row by index");
    check(keyed_rows[0][1], 40'h0000000506, "row default");
    check(keyed_table[1][1], 8, "row in order");
    check(keyed_table[0][1], 9, "default of rows");
    check(defaults[2], 40'h0000000102, "array default");
    check(casts[0], 40'h0000000102, "array of casts");
    check(casts[1], 40'h0000000403, "array of casts by name");
    check(selected[0], 40'h0000000102, "selected");
    check(selected[1], 40'h0000000505, "structure default");
    check(repeated[3], 40'h0000000102, "repeated");
    check(two[1][0], 40'h0000000506, "two dimensions");
    check(dynamic[1], 40'h0000000304, "dynamic array");
    check(queue[1], 40'h0000000304, "queue");
    check(concatenated[0], 40'h0000000102, "concatenation");
    check(keyed[7], 40'h0000000102, "associative array");
    check(nested[0], 44'h00000001023, "nested structure");
    check(named_array[0], 40'h0000000102, "array type");
    check(named_queue[0], 40'h0000000102, "queue type");
    check(bytes[0], 16'h0102, "packed array");
    check(bytes[1], 16'h0303, "packed array default");
    check(deep, 32'h01020304, "packed array of arrays");
    check(packed_array, 80'h00000001020000000304, "packed array of structures");
    check(records[0].b, 40'h0000000203, "record member");
    check(records[1].b, 40'h0000000605, "record member by name");
    check(record_queue.size(), 2, "records");
    check(record_queue[1].b, 40'h0000000506, "queue of records");
    check(record_map["k"].b, 40'h0000000203, "map of records");
    check(texts[1].a, 3, "queue of records with text");
    if (texts[1].s != "yz") begin
      failures++;
      $display("FAIL text %s", texts[1].s);
    end
    check(pk_array[1], 40'h0000000304, "package array");
    check(pk_queue[1], 40'h0000000303, "package queue");
    check(pk_records[0].b, 40'h0000000203, "package queue of records");
    check(holder::shared[1], 40'h0000000304, "static property");
    check(h.own[1], 40'h0000000304, "property");
    statics();
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_patterns_and_aggregates ====
// IEEE 1800-2017 21.2.1.7: %p assignment patterns in $sformatf; 7.2: members
// of an unpacked structure variable, including string and real members;
// 10.9 and 6.8: container declaration initializers; 10.10: unpacked array
// concatenation into queues and dynamic arrays; 6.22.3: an integral value
// assigned to a packed structure; 6.7.1: a net of a packed structure type;
// 5.9: string literals and $random inside a concatenation; 12.5: case
// comparison signedness and real case items; 6.20.2: real parameters with
// integral initializers; 13.4.3: a recursive constant function; 7.4.2:
// C-style sizes in later unpacked dimensions.
module sv_patterns_and_aggregates;
  typedef struct { int a; logic [3:0] b; string s; real r; } record_t;
  typedef struct packed { logic [7:0] high; logic [7:0] low; } word_t;
  typedef enum { RED, GREEN } color_t;

  record_t rec;
  word_t word;
  wire struct packed { logic [3:0] x; logic [3:0] y; } pair = 8'h5a;
  int q[$] = '{1, -2, 3};
  int fixed_values[2][3] = '{'{1, 2, 3}, '{4, 5, 6}};
  logic [3:0] defaults[4] = '{default: 4'hf};
  string names[2] = '{"a", "b"};
  int dyn[];
  string text_queue[$];
  color_t color = GREEN;
  int failures = 0;

  localparam real half = 1;
  localparam integer limit = half * 4;

  function integer factorial(input integer n);
    if (n > 1) factorial = n * factorial(n - 1);
    else factorial = n;
  endfunction
  localparam integer six_factorial = factorial(6);

  function [2:0] classify(input signed [2:0] value);
    case (value)
      4'b1100: classify = 1;
      3'sb100: classify = 2;
      2'sb10:  classify = 3;
      default: classify = 4;
    endcase
  endfunction

  function [2:0] classify_real(input real value);
    case (value)
      1:    classify_real = 1;
      -1.0: classify_real = 2;
      default: classify_real = 3;
    endcase
  endfunction

  task check(input string got, input string expected, input string what);
    if (got != expected) begin
      $display("FAIL %s: got '%s' expected '%s'", what, got, expected);
      failures++;
    end
  endtask

  task check_int(input int got, input int expected, input string what);
    if (got != expected) begin
      $display("FAIL %s: got %0d expected %0d", what, got, expected);
      failures++;
    end
  endtask

  initial begin
    int value;
    rec.a = 3;
    rec.b = 4'ha;
    rec.s = "z";
    rec.r = 2;
    check($sformatf("%p", rec), "'{a:3,b:10,s:\"z\",r:2}", "structure pattern");
    check($sformatf("%0d %s %0g", rec.a, rec.s, rec.r), "3 z 2",
        "structure members");
    check($sformatf("%p", q), "'{1,-2,3}", "queue initializer");
    check($sformatf("%p", fixed_values), "'{'{1,2,3},'{4,5,6}}",
        "multidimensional initializer");
    check($sformatf("%p", defaults), "'{15,15,15,15}", "default initializer");
    check($sformatf("%p %p", names, color), "'{\"a\",\"b\"} GREEN",
        "string array and enumeration patterns");
    q = {q, 4};
    q = {0, q};
    dyn = {q, fixed_values[1][0]};
    text_queue = {"x", names[1]};
    check($sformatf("%p %p %p", q, dyn, text_queue),
        "'{0,1,-2,3,4} '{0,1,-2,3,4,4} '{\"x\",\"b\"}",
        "unpacked array concatenation");
    q = {};
    check_int(q.size(), 0, "empty concatenation");
    word = 16'haa55;
    check_int(word.high, 8'haa, "integral value to packed structure");
    #1;
    check_int(pair.y, 4'ha, "net of a packed structure type");
    value = {8'h01, "C"};
    check_int(value, 16'h0143, "string literal in a concatenation");
    value = {$random} % 1;
    check_int(value, 0, "$random in a concatenation");
    check_int(classify(3'sb100), 2, "unsigned case context");
    check_int(classify(3'sb010), 3, "unsigned case zero extension");
    check_int(classify_real(1.0), 1, "real case expression");
    check_int(classify_real(-1.0), 2, "real case item");
    check($sformatf("%0g %0d", half, limit), "1 4", "real parameter");
    check_int(six_factorial, 720, "recursive constant function");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_port_width_mismatch ====
// IEEE 1800-2017 23.3.3: each port connection is a continuous assignment
// from source to sink under the assignment-compatibility rules of 6.22.3, so
// an actual of a different packed width is zero-extended or truncated.
module narrow_leaf(input logic [3:0] a, output logic [3:0] y);
  assign y = a + 4'd1;
endmodule

module sv_port_width_mismatch;
  logic [7:0] wide_in = 8'hA7;
  logic [1:0] narrow_in = 2'b10;
  wire [7:0] wide_out;
  wire [1:0] narrow_out;
  narrow_leaf truncating (.a(wide_in), .y(wide_out));
  narrow_leaf padding (.a(narrow_in), .y(narrow_out));
  initial begin
    #1;
    // a = 4'h7 (truncated); y = 4'h8 zero-extended to 8 bits.
    // a = 4'b0010 (zero-extended); y = 4'b0011 truncated to 2 bits.
    if (wide_out === 8'h08 && narrow_out === 2'b11) $display("PASS");
    else $display("FAIL wide_out=%h narrow_out=%b", wide_out, narrow_out);
  end
endmodule


// ==== sv_procedural_inferred_clock_ab4 ====
// The clock inferred for a procedural concurrent assertion (IEEE 1800-2023
// 16.14.6). Each procedure holds a cover with the inferred clock and one that
// writes the clock the rule gives out, so by 16.14.6 they count the same
// attempts:
//  - a) the event control lists posedge clk and negedge rst; rst is used in
//    the body, so posedge rst cannot be the clock (c, 2) and the one event
//    expression left, posedge clk, is.
//  - b) `posedge clk iff en`: the clock is the whole event expression, so the
//    attempts begin at the posedges of clk at which en is 1; they are
//    fewer than the posedges of clk.
//  - c) an initial procedure with one event control, @(posedge clk), infers
//    that edge.
module top;
  logic clk = 0, rst = 1, en = 0, q = 0;
  int a_inf = 0, a_exp = 0, b_inf = 0, b_exp = 0, c_inf = 0, c_exp = 0;
  int edges = 0;

  always #5 clk = ~clk;
  always @(posedge clk) edges++;
  // en is 1 in the cycles that start at 15 and 35 only.
  initial begin
    #12 en = 1;
    #10 en = 0;
    #10 en = 1;
    #10 en = 0;
  end

  always @(posedge clk or negedge rst) begin
    if (!rst) q <= 0;
    ca_inf: cover property (1'b1) a_inf++;
    ca_exp: cover property (@(posedge clk) 1'b1) a_exp++;
  end

  always @(posedge clk iff en) begin
    cb_inf: cover property (1'b1) b_inf++;
    cb_exp: cover property (@(posedge clk iff en) 1'b1) b_exp++;
  end

  initial begin
    @(posedge clk);
    cc_inf: cover property (1'b1) c_inf++;
    cc_exp: cover property (@(posedge clk) 1'b1) c_exp++;
  end

  initial begin
    #100;
    if (a_inf != a_exp || a_inf == 0) begin
      $display("FAIL a %0d %0d", a_inf, a_exp);
    end else if (b_inf != b_exp || b_inf == 0 || b_inf >= edges) begin
      $display("FAIL b %0d %0d edges %0d", b_inf, b_exp, edges);
    end else if (c_inf != c_exp || c_inf == 0) begin
      $display("FAIL c %0d %0d", c_inf, c_exp);
    end else begin
      $display("PASS");
    end
    // The clock runs forever; the check ends the run.
    $finish;
  end
endmodule


// ==== sv_property_kinds_checked ====
// IEEE 1800-2023 16.12: the property operators of the concurrent assertion
// monitor (not, and, or, implies, iff, if/else, nexttime, always, s_eventually,
// until, until_with, accept_on) and the sequence operators throughout,
// first_match, intersect and within, each asserted (the failures are counted
// by the else action) and covered (every successful attempt, vacuous ones
// included, 16.14.3) over 16 clock ticks. Sample n (the posedge at 10 n + 5)
// sees the table value n - 1 applied at the negedge before it, and 0 for
// n = 0 (16.5.1). Attempts not decided when the run ends report nothing
// (16.12.2). The expected counts are derived by evaluating each operator
// over the sampled table directly:
//
//   q1  always a                             fail 14, success  0
//   q2  nexttime a                           fail  6, success  9
//   q3  a until b                            fail  4, success 11
//   q4  a until_with b                       fail  9, success  6
//   q5  s_eventually [1:3] b                 fail  0, success 14
//   q6  always [1:2] c                       fail 10, success  4
//   q7  if (a) b else c                      fail  9, success  7
//   q8  (a ##1 b) and (b ##1 c)              fail 13, success  3
//   q9  (a ##1 b) or (b ##1 c)               fail  5, success 10
//   q10 a implies b                          fail  5, success 11
//   q11 a iff b                              fail  9, success  7
//   q12 accept_on (d) (a |-> ##2 b)          fail  2, success 12
//   q13 c throughout (a ##1 b)               fail 14, success  1
//   q14 first_match(a ##[1:2] b)             fail  7, success  7
//   q15 (a ##[1:2] b) intersect (c[*2:3])    fail 13, success  1
//   q16 b within (a ##2 c)                   fail  8, success  6
module sv_property_kinds_checked;
  bit clk = 0;
  always #5 clk = ~clk;
  logic a = 0, b = 0, c = 0, d = 0;
  int cyc = 0;
  logic ta [0:15] = '{1'b1, 1'b1, 1'b0, 1'b1, 1'b0, 1'b0, 1'b1, 1'b1, 1'b1, 1'b0, 1'b0, 1'b1, 1'b0, 1'b1, 1'b1, 1'b0};
  logic tb [0:15] = '{1'b0, 1'b1, 1'b1, 1'b0, 1'b0, 1'b1, 1'b0, 1'b1, 1'b1, 1'b1, 1'b0, 1'b0, 1'b1, 1'b1, 1'b0, 1'b0};
  logic tc [0:15] = '{1'b0, 1'b0, 1'b1, 1'b1, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, 1'b1, 1'b1, 1'b0, 1'b0, 1'b1, 1'b1, 1'b0};
  logic td [0:15] = '{1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0};
  always @(negedge clk) begin
    a = ta[cyc]; b = tb[cyc]; c = tc[cyc]; d = td[cyc];
    cyc <= cyc + 1;
  end
  int f1 = 0, s1 = 0, f2 = 0, s2 = 0, f3 = 0, s3 = 0, f4 = 0, s4 = 0, f5 = 0, s5 = 0, f6 = 0, s6 = 0, f7 = 0, s7 = 0, f8 = 0, s8 = 0, f9 = 0, s9 = 0, f10 = 0, s10 = 0, f11 = 0, s11 = 0, f12 = 0, s12 = 0, f13 = 0, s13 = 0, f14 = 0, s14 = 0, f15 = 0, s15 = 0, f16 = 0, s16 = 0;
  assert property (@(posedge clk) always a) else f1++;
  cover property (@(posedge clk) always a) s1++;
  assert property (@(posedge clk) nexttime a) else f2++;
  cover property (@(posedge clk) nexttime a) s2++;
  assert property (@(posedge clk) a until b) else f3++;
  cover property (@(posedge clk) a until b) s3++;
  assert property (@(posedge clk) a until_with b) else f4++;
  cover property (@(posedge clk) a until_with b) s4++;
  assert property (@(posedge clk) s_eventually [1:3] b) else f5++;
  cover property (@(posedge clk) s_eventually [1:3] b) s5++;
  assert property (@(posedge clk) always [1:2] c) else f6++;
  cover property (@(posedge clk) always [1:2] c) s6++;
  assert property (@(posedge clk) if (a) b else c) else f7++;
  cover property (@(posedge clk) if (a) b else c) s7++;
  assert property (@(posedge clk) (a ##1 b) and (b ##1 c)) else f8++;
  cover property (@(posedge clk) (a ##1 b) and (b ##1 c)) s8++;
  assert property (@(posedge clk) (a ##1 b) or (b ##1 c)) else f9++;
  cover property (@(posedge clk) (a ##1 b) or (b ##1 c)) s9++;
  assert property (@(posedge clk) a implies b) else f10++;
  cover property (@(posedge clk) a implies b) s10++;
  assert property (@(posedge clk) a iff b) else f11++;
  cover property (@(posedge clk) a iff b) s11++;
  assert property (@(posedge clk) accept_on (d) (a |-> ##2 b)) else f12++;
  cover property (@(posedge clk) accept_on (d) (a |-> ##2 b)) s12++;
  assert property (@(posedge clk) c throughout (a ##1 b)) else f13++;
  cover property (@(posedge clk) c throughout (a ##1 b)) s13++;
  assert property (@(posedge clk) first_match(a ##[1:2] b)) else f14++;
  cover property (@(posedge clk) first_match(a ##[1:2] b)) s14++;
  assert property (@(posedge clk) (a ##[1:2] b) intersect (c[*2:3])) else f15++;
  cover property (@(posedge clk) (a ##[1:2] b) intersect (c[*2:3])) s15++;
  assert property (@(posedge clk) b within (a ##2 c)) else f16++;
  cover property (@(posedge clk) b within (a ##2 c)) s16++;
  int failures = 0;
  task check(input int got, input int expected, input string what);
    if (got !== expected) begin
      $display("FAIL %s: got %0d expected %0d", what, got, expected);
      failures++;
    end
  endtask
  initial begin
    #160;
    check(f1, 14, "always a failures");
    check(s1, 0, "always a successes");
    check(f2, 6, "nexttime a failures");
    check(s2, 9, "nexttime a successes");
    check(f3, 4, "a until b failures");
    check(s3, 11, "a until b successes");
    check(f4, 9, "a until_with b failures");
    check(s4, 6, "a until_with b successes");
    check(f5, 0, "s_eventually [1:3] b failures");
    check(s5, 14, "s_eventually [1:3] b successes");
    check(f6, 10, "always [1:2] c failures");
    check(s6, 4, "always [1:2] c successes");
    check(f7, 9, "if (a) b else c failures");
    check(s7, 7, "if (a) b else c successes");
    check(f8, 13, "(a ##1 b) and (b ##1 c) failures");
    check(s8, 3, "(a ##1 b) and (b ##1 c) successes");
    check(f9, 5, "(a ##1 b) or (b ##1 c) failures");
    check(s9, 10, "(a ##1 b) or (b ##1 c) successes");
    check(f10, 5, "a implies b failures");
    check(s10, 11, "a implies b successes");
    check(f11, 9, "a iff b failures");
    check(s11, 7, "a iff b successes");
    check(f12, 2, "accept_on (d) (a |-> ##2 b) failures");
    check(s12, 12, "accept_on (d) (a |-> ##2 b) successes");
    check(f13, 14, "c throughout (a ##1 b) failures");
    check(s13, 1, "c throughout (a ##1 b) successes");
    check(f14, 7, "first_match(a ##[1:2] b) failures");
    check(s14, 7, "first_match(a ##[1:2] b) successes");
    check(f15, 13, "(a ##[1:2] b) intersect (c[*2:3]) failures");
    check(s15, 1, "(a ##[1:2] b) intersect (c[*2:3]) successes");
    check(f16, 8, "b within (a ##2 c) failures");
    check(s16, 6, "b within (a ##2 c) successes");
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_queue_pop_result_type_20261013 ====
module sv_queue_pop_result_type;
  shortint signed_values[$];
  bit [15:0] unsigned_values[$];
  string formatted;
  int result_value;
  longint size_value;
  initial begin
    signed_values = '{-1, -2, -3, -4, -5};
    unsigned_values = '{16'hffff, 16'hfffe, 16'hfffd};
    if ({signed_values.pop_front()} !== 16'hffff)
      $fatal(1, "pop result lost its self-determined width");
    if (signed_values.pop_front() >= 0 || unsigned_values.pop_front() <= 0)
      $fatal(1, "pop result lost its element signedness");
    formatted = $sformatf("%0d %0d", signed_values.pop_front(), unsigned_values.pop_front());
    if (formatted != "-3 65534")
      $fatal(1, "pop result format type differs");
    result_value = signed_values.pop_front() + 1;
    if (result_value != -3)
      $fatal(1, "signed arithmetic on pop result differs");
    result_value = signed_values.pop_front() + 32'd1;
    if (result_value != 65532)
      $fatal(1, "unsigned arithmetic context sign-extended a pop result");
    if (signed_values.size() != 0 || unsigned_values.size() != 1)
      $fatal(1, "type inspection executed a pop");
    size_value = result_value ? unsigned_values.size() : 64'h123;
    if (size_value != 1 || unsigned_values.size() < -1)
      $fatal(1, "size result must be a signed int extended in context");
    $display("PASS");
  end
endmodule


// ==== sv_randsequence ====
// IEEE 1800-2017 18.17: randsequence with weights, if, case, repeat, rand
// join, break, return and production arguments; zero weights make every
// selection deterministic. xsim 2025.2 does not simulate randsequence; the
// expected sums follow 18.17.1-18.17.7.
module sv_randsequence;
  int failures = 0;

  function automatic int sequence_sum(input bit stop_early);
    int x = 0;
    int mode = 2;
    randsequence (main)
      main : first second third;
      first : { x = x + 1; } | { x = x + 1000; } := 0;
      second : if (stop_early) quit else more;
      more : repeat (3) add(10);
      quit : { break; };
      third : case (mode) 1 : add(100); 2 : add(200); default : add(400); endcase
        fourth;
      fourth : rand join add(1) add(2);
      void add(int y) : { x = x + y; if (y > 0) return; x = x + 5000; };
    endsequence
    return x;
  endfunction

  initial begin
    if (sequence_sum(1'b0) != 1 + 30 + 200 + 3) begin
      $display("FAIL randsequence: %0d", sequence_sum(1'b0));
      failures++;
    end
    if (sequence_sum(1'b1) != 1) begin
      $display("FAIL randsequence break: %0d", sequence_sum(1'b1));
      failures++;
    end
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule


// ==== sv_randsequence_recursion_batch89 ====
// Recursive randsequence productions (IEEE 1800-2017 18.17): direct and
// mutual recursion ended by `break` or by an `if` item, a `repeat` of a
// recursive production, and inline productions called between them.
module top_c1;
  int depth, trail, count;
  bit ok = 1;

  initial begin
    depth = 0;
    trail = 0;
    randsequence(main)
      main : step step down down;
      down : { depth++; if (depth >= 3) break; } step down;
      step : { trail = trail * 10 + 1; };
    endsequence
    if (depth != 3 || trail != 1111) begin
      $display("FAIL direct %0d %0d", depth, trail);
      ok = 0;
    end

    count = 0;
    trail = 0;
    randsequence(ping)
      ping : { count++; trail = trail * 10 + 1; } if (count < 4) pong;
      pong : { trail = trail * 10 + 2; } ping;
    endsequence
    if (count != 4 || trail != 1212121) begin
      $display("FAIL mutual %0d %0d", count, trail);
      ok = 0;
    end

    count = 0;
    randsequence(top_rule)
      top_rule : repeat (2) tree;
      tree : { count++; } if (count < 5) tree;
    endsequence
    if (count != 6) begin
      $display("FAIL repeat %0d", count);
      ok = 0;
    end

    if (ok) $display("PASS");
  end
endmodule


// ==== sv_real_to_time_assignment_batch58 ====
// IEEE 1800-2017 6.12.2: real assignments to integral types round to the
// nearest integer, with exact ties rounded away from zero.
module sv_real_to_time_assignment_batch58;
  timeunit 1ns;
  timeprecision 10ps;

  real real_source;
  realtime realtime_source;
  shortreal shortreal_source;
  time time_value;
  longint signed signed_value;
  longint unsigned integral_source;
  integer matched;

  initial begin
    // Exercise the real result produced by the scanf2 %t witness before its
    // assignment to the unsigned 64-bit time type.
    $timeformat(-3, 2, "ms", 10);
    matched = $sscanf("8.125", "%t", real_source);
    if (matched != 1 || real_source != 8130000.0)
      $fatal(1, "the %t source value must be scaled before assignment");
    time_value = real_source;
    if (time_value !== 64'd8130000)
      $fatal(1, "real-to-time assignment must convert the numeric value");

    realtime_source = 8130000.0;
    time_value = realtime_source;
    if (time_value !== 64'd8130000)
      $fatal(1, "realtime-to-time assignment");

    shortreal_source = 8130000.0;
    time_value = shortreal_source;
    if (time_value !== 64'd8130000)
      $fatal(1, "shortreal-to-time assignment");

    real_source = 12.49;
    time_value = real_source;
    if (time_value !== 64'd12)
      $fatal(1, "positive real fractional rounding below half");
    real_source = 12.5;
    time_value = real_source;
    if (time_value !== 64'd13)
      $fatal(1, "positive real tie rounds away from zero");

    real_source = -2.49;
    signed_value = real_source;
    if (signed_value !== -64'sd2)
      $fatal(1, "negative real fractional rounding above negative half");
    real_source = -2.5;
    signed_value = real_source;
    if (signed_value !== -64'sd3
        || signed_value[63:0] !== 64'hfffffffffffffffd)
      $fatal(1, "negative real tie rounds away from zero");

    integral_source = 64'h0123456789abcdef;
    time_value = integral_source;
    if (time_value !== 64'h0123456789abcdef)
      $fatal(1, "integral-to-time assignment preserves all 64 bits");

    $display("PASS");
    $finish;
  end
endmodule

// ==== sv_type_matching ====
// Which types match (IEEE 1800-2017 6.22.1): `type(a) == type(b)` and the
// static variable of a class specialization, one for matching types (8.25).
package sv_type_matching_pkg;
  parameter int W = 8, P3 = 3;
  class Pass #(type T = int); typedef T t; endclass
  class Count #(type T = int);
    static int count;
    static function int inc(); count++; return count; endfunction
  endclass
  typedef struct packed { bit [3:0] a; } first_t;
  typedef struct packed { bit [3:0] a; } second_t;
  typedef first_t renamed_t;
  typedef renamed_t [1:0] pair_t;
  typedef logic [W-3:6] computed_t;
  typedef int key_t;
  typedef bit signed [31:W-8] wide_key_t;
  typedef logic [W-5:0] nibble_t;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } halves_t;
  class Item; int v = 3; function int next(); return v + 1; endfunction endclass
  // Types a class declares, used outside it by their selected names (8.23).
  class Holder;
    typedef Item item_t;
    typedef Item queue_t[$];
    typedef struct { int i; Item item; } record_t;
    typedef halves_t [1:0] halves_pair_t;
    typedef logic [3:0] nibble_t;
  endclass
  class Derived extends Holder; endclass
  // A class and its package each declare a type of this name.
  typedef byte shared_name_t;
  class Narrow; typedef logic [2:0] shared_name_t; typedef virtual sv_type_matching_if port_array_t[2]; endclass
  class Relay; typedef Holder::item_t item_t; endclass
endpackage
interface sv_type_matching_if; logic [3:0] data; endinterface
// A module's type parameter takes the whole of a packed array named in a class.
module sv_type_matching_actual #(type T = int) ();
  T value;
endmodule
module sv_type_matching;
  import sv_type_matching_pkg::*;
  Holder::item_t held, held_array[2];
  Derived::item_t inherited;
  Holder::queue_t held_queue;
  Holder::record_t held_record;
  struct { Holder::halves_pair_t f; int k; } with_pair;
  Holder::halves_pair_t pair_value;
  Holder::nibble_t [1:0] nibble_pairs[2];
  sv_type_matching_actual #(Holder::halves_pair_t) actual();
  Narrow::shared_name_t narrow;
  shared_name_t wide_one;
  Holder::item_t sorted[$];
  Relay::item_t relayed;
  sv_type_matching_if port();
  Narrow::port_array_t ports;
  // A name of the module does not change the bounds a package wrote.
  localparam int W = 100;
  class Names;
    typedef computed_t [P3+1:P3] in_class_t[];
    typedef first_t in_class_struct_t;
  endclass
  typedef logic [4:3][5:6] bits_t;
  typedef computed_t [4:3] named_t;
  typedef bits_t dynamic_t[];
  typedef byte plain_key_t[int];
  typedef byte named_key_t[key_t];
  typedef byte computed_key_t[wide_key_t];
  int failures = 0;
`define CT(what, ok) if (!(ok)) begin failures++; $display("FAIL %s", what); end
  initial begin
    `CT("a rename of a structure", type(first_t) == type(renamed_t))
    `CT("two structures alike", type(first_t) != type(second_t))
    `CT("dimensions over a type with computed bounds", type(named_t) == type(bits_t))
    `CT("a dynamic array against its element", type(dynamic_t) != type(bits_t))
    `CT("a renamed index type", type(plain_key_t) == type(named_key_t))
    `CT("an index type with computed bounds", type(plain_key_t) == type(computed_key_t))
    void'(Count#(int)::inc());
    void'(Count#(bit signed [31:0])::inc());
    void'(Count#(Pass#(key_t)::t)::inc());
    `CT("int written three ways", Count#(int)::count == 3)
    void'(Count#(bits_t)::inc());
    void'(Count#(named_t)::inc());
    void'(Count#(computed_t [4:3])::inc());
    `CT("a packed array written three ways", Count#(bits_t)::count == 3)
    void'(Count#(dynamic_t)::inc());
    void'(Count#(Names::in_class_t)::inc());
    `CT("a dynamic array named in a class", Count#(dynamic_t)::count == 2)
    void'(Count#(first_t [1:0])::inc());
    void'(Count#(pair_t)::inc());
    void'(Count#(renamed_t [1:0])::inc());
    void'(Count#(Names::in_class_struct_t [1:0])::inc());
    `CT("a packed array of a structure", Count#(pair_t)::count == 4)
    void'(Count#(second_t [1:0])::inc());
    `CT("a packed array of another structure", Count#(second_t [1:0])::count == 1)
    void'(Count#(plain_key_t)::inc());
    void'(Count#(computed_key_t)::inc());
    `CT("an associative array with a computed index type", Count#(plain_key_t)::count == 2)
    held = new;
    `CT("a handle type selected from a class", held.v == 3 && held.next() == 4)
    held_array[1] = new;
    held_array[1].v = 5;
    `CT("an array of handles of a selected type", held_array[1].v == 5 && held_array[1].next() == 6)
    inherited = new;
    `CT("a handle type selected through a derived class", inherited.v == 3)
    held_queue.push_back(held);
    `CT("a queue of handles named in a class", held_queue[0].v == 3)
    held_record.item = held;
    `CT("a handle in a structure named in a class", held_record.item.next() == 4)
    with_pair.f = 16'h12a5;
    `CT("a structure member that is a packed array of structures", with_pair.f === 16'h12a5 && $bits(with_pair) == 48)
    pair_value = '{'{4'd1, 4'd2}, '{4'd3, 4'd4}};
    `CT("a pattern for a packed array of structures named in a class", pair_value === 16'h1234)
    actual.value = 16'h12a5;
    `CT("a packed array of structures as a type actual", actual.value === 16'h12a5)
    nibble_pairs[1] = 8'ha5;
    `CT("elements of dimensions over a type of a class", nibble_pairs[1][1] === 4'ha && nibble_pairs[1][0] === 4'h5)
    narrow = '1;
    wide_one = '1;
    `CT("a type selected from a class, not the imported one of its name", narrow === 3'd7 && $bits(narrow) == 3 && wide_one == -1)
    for (int i = 0; i < 3; i++) begin
      automatic Item entry = new;
      entry.v = 9 - i;
      sorted.push_back(entry);
    end
    sorted.sort with (item.v);
    `CT("a queue of handles of a selected type is sorted by a member", sorted[0].v == 7 && sorted[2].v == 9)
    `CT("a reduction over handles of a selected type", sorted.sum with (item.v) == 24)
    begin
      automatic int found[$] = sorted.find_last_index with (item.index == 1);
      `CT("the index of an iterator over handles", found.size() == 1 && found[0] == 1)
    end
    `CT("a member of a popped handle of a selected type", sorted.pop_front().v == 7)
    relayed = new;
    `CT("a handle type selected through two classes", relayed.v == 3)
    ports[1] = port;
    ports[1].data = 4'd3;
    `CT("an array of virtual interfaces named in a class", port.data === 4'd3)
    begin
      typedef nibble_t [3:0] in_block_t;
      typedef Pass#(logic [3:0])::t [1:0] selected_t;
      automatic in_block_t block_value = 16'hba98;
      automatic selected_t selected_value = 8'h3c;
      `CT("a block typedef over a type with computed bounds", $bits(block_value) == 16 && block_value[3] === 4'hb)
      `CT("a block typedef over a type of a specialization", selected_value[1] === 4'h3)
    end
    if (failures == 0) $display("PASS");
  end
`undef CT
endmodule
