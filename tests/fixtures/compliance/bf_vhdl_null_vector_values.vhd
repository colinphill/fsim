-- fsim: top=bf_vhdl_null_vector_values std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Null arrays through conversions, returns, assignments and actuals (IEEE 1076-2008 5.3.2.2, 9.3.6, 10.6.2.1).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity bf_vhdl_null_vector_values is end entity;
architecture sim of bf_vhdl_null_vector_values is
  function same(v : signed) return signed is
  begin
    return v;
  end function;
  function plain(v : unsigned) return std_logic_vector is
    variable t : unsigned(v'range) := v;
  begin
    return std_logic_vector(t);
  end function;
  function direct(v : unsigned) return std_logic_vector is
  begin
    return std_logic_vector(v);
  end function;
  -- The value in the target's length; a null one when either is null.
  function fit(value, target : signed) return signed is
    alias a : signed(value'length - 1 downto 0) is value;
    variable v : signed(target'length - 1 downto 0) := (others => '0');
  begin
    if value'length = 0 or target'length = 0 then
      return v;
    end if;
    v(a'length - 1 downto 0) := a;
    return v;
  end function;
  function fit(value, target : unsigned) return unsigned is
  begin
    return unsigned(fit(signed(value), signed(target)));
  end function;
  function widen(v : std_logic_vector; size : natural) return std_logic_vector is
    variable result : std_logic_vector(size - 1 downto 0) := (others => '0');
  begin
    if v'length /= 0 then
      result(v'length - 1 downto 0) := v;
    end if;
    return result;
  end function;
begin
  process
    variable calls : natural := 0;
    impure function empty_signed return signed is
      variable result : signed(-1 downto 0);
    begin
      calls := calls + 1;
      return result;
    end function;
    variable n : signed(-1 downto 0);
    variable u : unsigned(0 downto 1);
    variable s : std_logic_vector(-1 downto 0);
    variable k : signed(3 downto 0) := "0101";
    variable w : signed(5 downto 0);
  begin
    n := same(n);
    assert direct(u) = s and direct(u)'length = 0 and direct("110") = "110" severity failure;
    n := fit(k, n);
    u := fit(unsigned(k), u);
    w := fit(k, w);
    assert n'length = 0 and fit(unsigned(k), u)'length = 0 and w = 5 severity failure;
    w := fit(n, w);
    assert w = 0 and fit(unsigned(k), unsigned(w)) = 5 severity failure;
    n := empty_signed;
    s := std_logic_vector(empty_signed);
    assert calls = 2 and n'length = 0 and s'length = 0 severity failure;
    assert std_logic_vector(u) = s and plain(u) = s and plain("101") = "101" severity failure;
    assert widen(std_logic_vector(n), 4) = "0000" and widen(std_logic_vector(k), 6) = "000101" severity failure;
    assert widen(std_logic_vector(same(n)), 2) = "00" and widen(plain(u) & '1', 2) = "01" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
