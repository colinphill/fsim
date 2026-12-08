// fsim: top=top
// SPDX-License-Identifier: Apache-2.0
// IEEE 1800-2017 25.3, 27.4, 6.10: an interface instance declared in a
// generate block names itself in that block's scope; a module instance of
// the same block given it as an interface port actual, by position or by
// name, binds that instance (each generated block its own) and declares no
// implicit net. Expected values from Vivado xsim 2025.2.1.
interface gen_bus_if;
  logic [7:0] d;
  function automatic logic [7:0] plus(input logic [7:0] k);
    return d + k;
  endfunction
endinterface

module gen_writer(gen_bus_if b);
  initial b.d = 8'd10;
endmodule

module gen_reader(gen_bus_if b, output logic [7:0] q);
  initial #1 q = b.plus(8'd3);
endmodule

module top;
  logic [7:0] q [0:2];
  for (genvar i = 0; i < 3; i++) begin : g
    gen_bus_if bi();
    gen_writer w(bi);
    gen_reader r(.b(bi), .q(q[i]));
    initial #2 bi.d = bi.d + i;
  end
  initial begin
    #3;
    if (q[0] !== 8'd13 || q[1] !== 8'd13 || q[2] !== 8'd13)
      $display("FAIL q %0d %0d %0d", q[0], q[1], q[2]);
    else if (g[0].bi.d !== 8'd10 || g[1].bi.d !== 8'd11 || g[2].bi.d !== 8'd12)
      $display("FAIL d %0d %0d %0d", g[0].bi.d, g[1].bi.d, g[2].bi.d);
    else
      $display("PASS");
  end
endmodule
