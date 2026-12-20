// fsim: top=sv_packed_dimension_limits std=2017
// SPDX-License-Identifier: Apache-2.0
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
