-- fsim: top=bf_uvvm_conditional_aggregate_string(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.5.3, 10.6.3, 9.3.2: the values of a conditional
-- assignment take the target's type; an aggregate and a string literal may
-- be its values. UVVM methods_tb writes
-- `v_byte := (others => '1') when idx < 9 else "1111ZZZZ";`; fsim reported
-- FSIM-VHDL-TYPE-001 (no interpretation of 'when').
-- Checked on nvc 1.23.1: PASS. Vivado xsim 2025.2.1: PASS.
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_conditional_aggregate_string is
end entity;

architecture test of bf_uvvm_conditional_aggregate_string is
  signal s : std_logic_vector(3 downto 0);
begin
  s <= "01ZX" when s'length = 4 else (others => '0');

  process
    variable v : std_logic_vector(7 downto 0);
  begin
    for idx in 0 to 1 loop
      v := (others => '1') when idx < 1 else "1111ZZZZ";
      if idx = 0 then
        assert v = "11111111" report "FAIL idx 0" severity failure;
      else
        assert v = "1111ZZZZ" report "FAIL idx 1" severity failure;
      end if;
    end loop;
    wait for 1 ns;
    assert s = "01ZX" report "FAIL signal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
