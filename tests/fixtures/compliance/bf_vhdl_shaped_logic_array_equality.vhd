-- fsim: top=bf_vhdl_shaped_logic_array_equality(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Two arrays of STD_LOGIC_VECTOR are equal when their elements are (IEEE
-- 1076-2008 9.2.3), however each was built: an aggregate filling a local
-- sized by a formal, or the actual's value.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_shaped_logic_array_equality is
end entity;

architecture sim of bf_vhdl_shaped_logic_array_equality is
  type sv is array (natural range <>) of std_logic_vector(3 downto 0);
  function filled(x : sv) return boolean is
    variable r : sv(x'range) := (others => x"0");
  begin
    return x = r;
  end function;
  function ranged(x : sv) return boolean is
  begin
    return x = (x'range => x"0");
  end function;
  function differs(x : sv) return boolean is
    variable r : sv(x'range) := (others => x"0");
  begin
    return x /= r;
  end function;
begin
  process
    variable zeros : sv(2 to 3) := (x"0", x"0");
    variable other : sv(1 downto 0) := (x"0", x"5");
  begin
    assert filled(zeros) and not filled(other) report "filled" severity failure;
    assert ranged(zeros) and not ranged(other) report "ranged" severity failure;
    assert not differs(zeros) and differs(other) report "differs" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
