// SPDX-License-Identifier: Apache-2.0
//
// Methods of two specializations of a parameterized class, called from two
// processes (IEEE 1800-2023 8.25).
class acc #(parameter int W = 8, type T = int);
  T total;
  function new(); total = 0; endfunction
  function automatic T mix(T x);
    return T'((x * W) ^ (x >> 1));
  endfunction
  function void add(T x);
    total += mix(x);
  endfunction
  task automatic add_n(int n);
    for (int i = 1; i <= n; i++) add(T'(i));
  endtask
  static function int width();
    return W * 3;
  endfunction
endclass

module top;
  int r1, r2;
  initial begin
    automatic acc #(8) a = new();
    automatic acc #(16, longint) b = new();
    a.add_n(5); b.add_n(7);
    r1 = int'(a.total) + acc#(8)::width() + int'(b.total) * 2 + acc#(16, longint)::width();
  end
  initial begin
    automatic acc #(8) c = new();
    automatic acc #(16, longint) d = new();
    #1;
    c.add_n(3); d.add(11); d.add_n(2);
    r2 = int'(c.total) * 5 + int'(d.total);
    #1 $display("ctx r1=%0d", r1);
    $display("ctx r2=%0d", r2);
  end
endmodule
