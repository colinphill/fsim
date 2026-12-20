// fsim: top=sv_container_member_selects std=2017
// SPDX-License-Identifier: Apache-2.0
// Bit and part selects of packed members of container elements, with run-time,
// constant and out-of-range positions (IEEE 1800-2017 7.4.5, 7.4.6, 11.5.1).
module sv_container_member_selects;
  typedef struct packed { logic [3:0] a; logic [11:0] b; } inner_t;
  typedef struct packed { inner_t in; logic [1:0][7:0] w; } outer_t;
  class holder;
    inner_t q[$];
    inner_t m[string];
    outer_t o[$];
  endclass

  inner_t q[$], d[], m[int];
  outer_t o[$];
  logic [7:0] bytes[2];
  holder h;
  int i, calls, failures;

  function int idx(int v);
    calls++;
    return v;
  endfunction

  task check(string what, logic [31:0] got, logic [31:0] want);
    if (got !== want) begin
      failures++;
      $display("FAIL %s: got %h want %h", what, got, want);
    end
  endtask

  initial begin
    h = new;
    q.push_back('0);
    d = new[1];
    d[0] = '0;
    m[0] = '0;
    o.push_back('0);
    h.q.push_back('0);
    h.m["k"] = '0;
    h.o.push_back('0);
    bytes[0] = 0;
    bytes[1] = 0;
    i = 5;

    q[0].b[i] = 1;
    d[0].b[i] = 1;
    m[0].b[i] = 1;
    h.q[0].b[i] = 1;
    h.m["k"].b[i] = 1;
    check("queue bit", q[0], 'h0020);
    check("dynamic array bit", d[0], 'h0020);
    check("associative bit", m[0], 'h0020);
    check("class queue bit", h.q[0], 'h0020);
    check("class associative bit", h.m["k"], 'h0020);

    q[0].b[i+:3] = 5;
    d[0].b[7:4] = 4'hc;
    m[0].b[i-:2] = 3;
    h.q[0].b[0] = 1;
    check("queue part", q[0], 'h00a0);
    check("dynamic array part", d[0], 'h00c0);
    check("associative part", m[0], 'h0030);
    check("class queue constant bit", h.q[0], 'h0021);

    o[0].in.b[i] = 1;
    o[0].w[1][i] = 1;
    h.o[0].in.b[3:0] = 4'h7;
    h.o[0].w[0] = 8'h3c;
    check("nested member", o[0], 'h00202000);
    check("class nested member", h.o[0], 'h0007003c);

    // The indices are evaluated once.
    q[idx(0)].b[idx(2)] = 1;
    check("indexed once", q[0], 'h00a4);
    check("index calls", calls, 2);

    // Outside the member nothing is written and X is read.
    q[0].b[40] = 1;
    i = 40;
    q[0].b[i] = 1;
    bytes[0][40] = 1;
    check("outside", q[0], 'h00a4);
    check("outside an array element", bytes[0], 0);
    check("read outside", q[0].b[40], 1'bx);
    q[0].b[12:9] = 4'b1001;
    check("partly outside", q[0], 'h02a4);
    q[0].b[10+:4] = 4'b1101;
    check("partly outside, indexed", q[0], 'h06a4);
    check("read partly outside", q[0].b[12:9], 4'bx011);

    if (failures == 0) $display("PASS");
    else $fatal(1, "%0d failures", failures);
    $finish;
  end
endmodule
