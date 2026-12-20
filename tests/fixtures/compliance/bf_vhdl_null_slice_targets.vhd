-- fsim: top=bf_vhdl_null_slice_targets std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 10.6.2.1: an assignment to a null slice evaluates its value, a function result of run-time length
-- too, and changes nothing when that value has no elements.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_null_slice_targets is
end entity;

architecture sim of bf_vhdl_null_slice_targets is
begin
  process
    variable calls : natural := 0;

    function plain(v : std_logic_vector) return std_logic_vector is
    begin
      return v;
    end function;

    impure function counted(v : std_logic_vector) return std_logic_vector is
      variable r : std_logic_vector(v'length - 1 downto 0);
    begin
      calls := calls + 1;
      r := v;
      return r;
    end function;

    impure function text(s : string) return string is
    begin
      calls := calls + 1;
      return s;
    end function;

    variable v : std_logic_vector(4 downto 0) := "10101";
    variable t : string(1 to 3) := "abc";
    variable n : integer := -1;
  begin
    v(-1 downto 0) := plain(v(-1 downto 0));
    v(-1 downto 0) := counted(v(-1 downto 0));
    assert calls = 1 severity failure;
    v(n downto 0) := counted(v(n downto 0));
    assert calls = 2 severity failure;
    v(-1 downto 0) := counted(v(n downto 0));
    assert calls = 3 severity failure;
    v(-1 downto 0) := "";
    t(1 to 0) := text(t(1 to n + 1));
    assert calls = 4 severity failure;
    assert v = "10101" and t = "abc" severity failure;
    v := counted(v);
    assert v = "10101" and calls = 5 severity failure;
    report "ACCEPTED";
    wait;
  end process;
end architecture;
