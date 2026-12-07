// SPDX-License-Identifier: Apache-2.0
//
// Interface methods called through three instances of two specializations.
interface bus_if #(parameter int W = 8);
  logic [W-1:0] data;
  int writes;
  // Touches no interface object: one program per specialization.
  function automatic int parity_of(int x);
    int p = 0;
    for (int i = 0; i < W; i++) p ^= (x >> i) & 1;
    return p;
  endfunction
  function automatic int scaled(int x);
    return x * W + 3;
  endfunction
  // Reads and writes the instance's objects.
  function automatic int peek();
    return int'(data);
  endfunction
  task automatic put(input int v);
    data = v[W-1:0];
    writes++;
  endtask
endinterface

module top;
  bus_if #(8) a();
  bus_if #(8) b();
  bus_if #(16) c();
  initial begin
    static int s = 0;
    a.writes = 0; b.writes = 0; c.writes = 0;
    s += a.parity_of(13) + a.scaled(5);
    s += b.parity_of(255) * 10 + b.scaled(7);
    s += c.parity_of(65535) * 100 + c.scaled(9);
    a.put(300); b.put(77); c.put(70000);
    s += a.peek() + b.peek() * 3 + c.peek();
    $display("ctx s=%0d", s);
    $display("ctx w=%0d", a.writes + b.writes * 2 + c.writes * 4);
  end
endmodule
