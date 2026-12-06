-- fsim: top=bf_partial_record_constant_aggregate_element(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 5.3.2.2, 9.3.3: a constant of a partially
-- constrained record subtype (one element left unconstrained) takes the
-- subtype of its value, so naming it as the element of an aggregate whose
-- context fully constrains the element (the UVVM ti_vvc_framework_support_pkg
-- shape) is legal; it is no one-bit scalar. nvc 1.23.1 and Vivado xsim
-- 2025.2.1 report "default 8".
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package bf_partial_record_constant_pkg is
  type t_direction is (TRANSMIT, RECEIVE);
  type t_cfg is record
    dut_address : unsigned;
    width       : positive;
    descr       : string;
  end record;
  constant C_DEF : t_cfg(dut_address(0 downto 0)) := (
    dut_address => (others => '0'), width => 8, descr => "default");
  type t_cfg_array is array (natural range <>) of t_cfg;
  type t_cfg_dir_array is array (t_direction range <>) of t_cfg_array;
  constant C_ARR : t_cfg_dir_array(t_direction'low to t_direction'high)(0 to 0)(
    dut_address(0 downto 0), descr(1 to 7)) := (others => (others => C_DEF));
end package;

use work.bf_partial_record_constant_pkg.all;

entity bf_partial_record_constant_aggregate_element is
end entity;

architecture test of bf_partial_record_constant_aggregate_element is
begin
  process
  begin
    assert C_ARR(RECEIVE)(0).descr = "default"
      report "FAIL descr '" & C_ARR(RECEIVE)(0).descr & "'";
    assert C_ARR(TRANSMIT)(0).width = 8
      report "FAIL width " & integer'image(C_ARR(TRANSMIT)(0).width);
    assert C_ARR(TRANSMIT)(0).dut_address'length = 1
      report "FAIL address length";
    report "PASS";
    wait;
  end process;
end architecture;
