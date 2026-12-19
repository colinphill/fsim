-- fsim: top=bf_vhdl_nested_out_formal_logic_generic_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An unassigned out formal of a procedure declared in a process starts at
-- the left bound of its subtype (IEEE 1076-2008 6.4.2.3, 14.6 b) 5)): a
-- STD_ULOGIC or STD_LOGIC range whose left bound is a generic or a
-- constant is known when the design is elaborated.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_nested_out_formal_logic_generic_range is
  generic (gs : std_ulogic := 'Z'; gl : std_logic := 'W');
end entity;

architecture sim of bf_vhdl_nested_out_formal_logic_generic_range is
  constant ks : std_ulogic := 'L';
  constant kg : std_ulogic := gs;
begin
  process
    procedure np(a : out std_ulogic range gs to 'H'; b : out std_logic range gl to 'H';
                 c : out std_ulogic range ks to 'H'; d : out std_ulogic range kg to 'H') is
    begin
    end procedure;
    variable va, vc, vd : std_ulogic := '0';
    variable vb : std_logic := '0';
  begin
    np(va, vb, vc, vd);
    assert va = 'Z' report "generic std_ulogic: " & std_ulogic'image(va) severity failure;
    assert vb = 'W' report "generic std_logic: " & std_logic'image(vb) severity failure;
    assert vc = 'L' report "constant: " & std_ulogic'image(vc) severity failure;
    assert vd = 'Z' report "generic-valued constant: " & std_ulogic'image(vd) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
