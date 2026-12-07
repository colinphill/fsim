// SPDX-License-Identifier: Apache-2.0
//
// Class methods, interface functions and tasks, and module functions called
// from three instances, with shared programs (REPLAN R4 SV half): a class
// method's program takes the object it runs on (its handle, IEEE 1800-2023
// 8.4, 8.11) as an argument, so every instance shares one program per
// method. Values: Vivado xsim 2025.2.1.
class counter;
  int n;
  int hist[$];
  function new(int start); n = start; endfunction
  function void bump(int k);
    n += k;
    hist.push_back(n);
  endfunction
  function int total();
    int s = 0;
    foreach (hist[i]) s += hist[i];
    return s;
  endfunction
endclass

interface bus_if;
  logic [7:0] data;
  int writes;
  function automatic int parity8(logic [7:0] v);
    return ^v;
  endfunction
  task automatic put(input logic [7:0] v);
    data = v;
    writes++;
  endtask
endinterface

module leaf #(parameter int W = 8, parameter int SEED = 1, parameter string TAG = "x") (bus_if b);
  function automatic int mix(int a, int b2);
    return a * 31 + b2 + SEED;
  endfunction
  counter c;
  int acc;
  initial begin
    c = new(SEED);
    for (int i = 0; i < 4; i++) begin
      c.bump(i + SEED);
      acc = mix(acc, i);
      b.put(8'(acc));
    end
    #1;
    $display("ctx %sn=%0d", TAG, c.n);
    $display("ctx %stotal=%0d", TAG, c.total());
    $display("ctx %sacc=%0d", TAG, acc);
    $display("ctx %spar=%0d", TAG, b.parity8(b.data));
    $display("ctx %swrites=%0d", TAG, b.writes);
  end
endmodule

module top;
  bus_if b0();
  bus_if b1();
  leaf #(.SEED(1), .TAG("a")) u0(b0);
  leaf #(.SEED(2), .TAG("b")) u1(b1);
  leaf #(.SEED(1), .TAG("c")) u2(b0);
endmodule
