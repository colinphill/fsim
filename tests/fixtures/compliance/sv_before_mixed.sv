// fsim: top=mixed_vhdl_delta_after_sv_write top=mixed_vhdl_flop_after_sv_flop top=mixed_vhdl_out_port_default top=mixed_vhdl_out_port_range_left_20261127 top=mixed_vhdl_port_values_in_sv_containers before=sv_before_mixed_prerequisite.vhd.in
// SPDX-License-Identifier: Apache-2.0
// Topic file: 5 self-checking designs, each run as its own top (run_compliance.cmake).

// ==== mixed_vhdl_delta_after_sv_write ====
// A SystemVerilog clock edge wakes the VHDL counter and the VHDL read port
// together, in the same Active region (S16), and the counter's update waits
// for the update phase (IEEE 1076-2019 14.7.5.3). The read port therefore
// samples the counter's value from before the edge: rdata is the table entry
// of the previous address.
module mixed_vhdl_delta_after_sv_write;
  reg clk = 1'b0;
  wire [7:0] rdata;
  wire [3:0] addr;
  integer cycle;
  integer errors = 0;

  mixed_delta_ram ram (.clk(clk), .rdata(rdata), .addr_o(addr));

  always #5 clk = ~clk;

  initial begin
    for (cycle = 0; cycle < 6; cycle = cycle + 1) begin
      @(posedge clk);
      #1;
      if (addr !== cycle + 1 || rdata !== cycle * 3) begin
        $display("cycle %0d: addr=%0d rdata=%0d, expected addr=%0d rdata=%0d",
                 cycle, addr, rdata, cycle + 1, cycle * 3);
        errors = errors + 1;
      end
    end
    if (errors == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== mixed_vhdl_flop_after_sv_flop ====
// An SV flop feeds a VHDL flop on the same SystemVerilog clock. The VHDL
// process that the clock edge wakes runs in the same Active region as the
// SV flop, before its nonblocking update, so it samples the SV flop's old
// value, as a second SV flop would. No standard orders zero-delay events
// across languages; this is the order Vivado gives (S16). The clock is
// written blocking, nonblocking, and through a continuous assignment.
module mixed_flop_sv_stage(input clk, input [7:0] d, output reg [7:0] q);
  always @(posedge clk) q <= d;
endmodule

module mixed_vhdl_flop_after_sv_flop;
  reg blocking_clk = 1'b0;
  reg nonblocking_clk = 1'b0;
  wire assigned_clk;
  reg [7:0] d = 8'h00;
  wire [7:0] m0, m1, m2, q0, q1, q2;
  integer errors = 0;

  assign assigned_clk = blocking_clk;

  mixed_flop_sv_stage s0(.clk(blocking_clk), .d(d), .q(m0));
  mixed_flop_vhdl_stage v0(.clk(blocking_clk), .d(m0), .q(q0));
  mixed_flop_sv_stage s1(.clk(nonblocking_clk), .d(d), .q(m1));
  mixed_flop_vhdl_stage v1(.clk(nonblocking_clk), .d(m1), .q(q1));
  mixed_flop_sv_stage s2(.clk(blocking_clk), .d(d), .q(m2));
  mixed_flop_vhdl_stage v2(.clk(assigned_clk), .d(m2), .q(q2));

  task check(input [7:0] m, input [7:0] q, input [7:0] want_m,
             input [7:0] want_q, input integer stage);
    if (m !== want_m || q !== want_q) begin
      $display("stage %0d: m=%h q=%h, expected m=%h q=%h",
               stage, m, q, want_m, want_q);
      errors = errors + 1;
    end
  endtask

  initial begin
    #5 d = 8'h11;
    #5 blocking_clk = 1'b1;
    nonblocking_clk <= 1'b1;
    #1;
    check(m0, q0, 8'h11, 8'hxx, 0);
    check(m1, q1, 8'h11, 8'hxx, 1);
    check(m2, q2, 8'h11, 8'hxx, 2);
    #4 blocking_clk = 1'b0;
    nonblocking_clk <= 1'b0;
    d = 8'h22;
    #5 blocking_clk = 1'b1;
    nonblocking_clk <= 1'b1;
    #1;
    check(m0, q0, 8'h22, 8'h11, 0);
    check(m1, q1, 8'h22, 8'h11, 1);
    check(m2, q2, 8'h22, 8'h11, 2);
    if (errors == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== mixed_vhdl_out_port_default ====
// A VHDL out port that nothing inside its entity drives is a source of its
// SystemVerilog actual with the port's default as its driving value, or
// T'LEFT without one (IEEE 1076-2019 6.5.2, 14.7.3.2): 'U' reads as x, a
// default '0' as 0, on a net and on a variable alike.
module mixed_vhdl_out_port_default;
  wire n0, n1, b1;
  wire [1:0] n2;
  logic v0, v1;
  logic [1:0] v2;
  integer errors = 0;

  mixed_vhdl_out_port_default_source nets(
    .q0(n0), .q1(n1), .q2(n2), .b1(b1));
  mixed_vhdl_out_port_default_source variables(
    .q0(v0), .q1(v1), .q2(v2), .b1());

  task check(input [1:0] got, input [1:0] want, input integer index);
    if (got !== want) begin
      $display("port %0d: %b, expected %b", index, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    #1;
    check({1'b0, n0}, 2'b0x, 0);
    check({1'b0, n1}, 2'b00, 1);
    check(n2, 2'b10, 2);
    check({1'b0, b1}, 2'b01, 3);
    check({1'b0, v0}, 2'b0x, 4);
    check({1'b0, v1}, 2'b00, 5);
    check(v2, 2'b10, 6);
    if (errors == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== mixed_vhdl_out_port_range_left_20261127 ====
// A VHDL out port's default value is T'LEFT of its subtype (IEEE 1076-2008
// 6.4.2.3, 6.5.2), and its SystemVerilog actual reads it until the VHDL
// process drives the port: a range-constrained BIT subtype starts at its
// left bound '1' (it used to read 0), an INTEGER subtype at 5 and X01 at
// 'X' (the VHDL side drives them only later). Vivado xsim 2025.2.1 reads
// the same values.
module mixed_vhdl_out_port_range_left_20261127;
  int i;
  bit b;
  logic x;
  integer errors = 0;

  mixed_vhdl_out_port_range_left_20261127_source u(.i(i), .b(b), .x(x));

  initial begin
    #1;
    if (i != 5) begin
      $display("i=%0d, expected 5", i);
      errors = errors + 1;
    end
    if (b !== 1'b1) begin
      $display("b=%b, expected 1", b);
      errors = errors + 1;
    end
    if (x !== 1'bx) begin
      $display("x=%b, expected x", x);
      errors = errors + 1;
    end
    if (errors == 0)
      $display("PASS");
    $finish;
  end
endmodule


// ==== mixed_vhdl_port_values_in_sv_containers ====
// SystemVerilog sees the four-state value of a VHDL std_logic_vector port ('H' is 1, 'L' is 0,
// 'U', 'W' and '-' are x): it can be stored in queues, arrays, structures and class properties.
module mixed_vhdl_port_values_in_sv_containers;
  typedef struct { int a; logic [7:0] l; } pair_t;
  class holder;
    int q[$];
  endclass
  reg clk = 1'b1;
  wire [7:0] value;
  int two_state[$];
  logic [7:0] four_state[$];
  logic [7:0] fixed[0:1];
  int keyed[int];
  pair_t pairs[$];
  holder h = new;
  int failures = 0;

  mixed_container_source source (.clk(clk), .value(value));

  task automatic step(logic [7:0] expected, int number);
    #5 clk = 0;
    #1;
    two_state.push_back(value);
    two_state[0] = value;
    four_state.push_back(value);
    four_state[0] = value;
    fixed[1] = value;
    keyed[3] = value;
    pairs.push_back('{value, value});
    pairs[0].l = value;
    h.q.push_back(value);
    if (value !== expected || two_state[$] !== number || two_state[0] !== number
        || four_state[$] !== expected || four_state[0] !== expected || fixed[1] !== expected
        || keyed[3] !== number || pairs[$].a !== number || pairs[$].l !== expected
        || pairs[0].l !== expected || h.q[$] !== number) begin
      failures++;
      $display("FAIL %b: %p %p %p %p %p %p", value, two_state, four_state, fixed, keyed, pairs, h.q);
    end
    #4 clk = 1;
  endtask

  initial begin
    step(8'b0000_1001, 9);
    step(8'b0000_0x11, 3);
    step(8'b0000_zxx1, 1);
    if (failures == 0) $display("PASS");
    $finish;
  end
endmodule
