// fsim: top=mixed_vhdl_out_port_range_left_20261127 before=mixed_vhdl_out_port_range_left_20261127_source.vhd.in
// SPDX-License-Identifier: Apache-2.0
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
