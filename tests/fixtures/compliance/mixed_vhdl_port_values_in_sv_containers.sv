// fsim: top=mixed_vhdl_port_values_in_sv_containers before=mixed_vhdl_port_values_in_sv_containers_source.vhd.in
// SPDX-License-Identifier: Apache-2.0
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
