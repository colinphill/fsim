-- fsim: top=m43_runtime_sized_locals(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.5, 5.3.2.2, 8.5, 9.2.5, 10.6.2.1, 16.8.5: locals of
-- subprograms whose index ranges are known only when the subprogram is
-- called (no access type in the design): UNSIGNED, SIGNED and
-- STD_LOGIC_VECTOR objects, element and whole assignment, slices,
-- concatenation, TO_INTEGER and 'LENGTH / 'RANGE / 'LEFT (F-K-V120).
-- Confirmed on Vivado xsim 2025.2.1.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m43_runtime_sized_locals is
end entity m43_runtime_sized_locals;

architecture t of m43_runtime_sized_locals is
  -- The binary value of the characters '1' of s, left first.
  function f(s : string) return integer is
    variable u : unsigned(s'length - 1 downto 0) := (others => '0');
  begin
    for i in s'range loop
      if s(i) = '1' then
        u := u(u'left - 1 downto 0) & '1';
      else
        u := u(u'left - 1 downto 0) & '0';
      end if;
    end loop;
    return to_integer(u);
  end function;

  function g(n : integer) return integer is
    variable v : std_logic_vector(n - 1 downto 0) := (others => '0');
    variable s : signed(1 to n) := (others => '1');
    variable u : unsigned(n downto 1);
    variable c : integer := 0;
  begin
    v(0) := '1';
    v(v'left) := '1';
    u := unsigned(v);
    for i in u'range loop
      if u(i) = '1' then
        c := c + 1;
      end if;
    end loop;
    assert v'length = n and u'left = n and s'left = 1
      report "bounds" severity error;
    s(n) := '0';
    -- s is all ones but its last element: -2.
    return to_integer(u) * 100 + c * 10 - to_integer(s);
  end function;
begin
  process
    variable v : string(1 to 4) := "1001";
    variable n : integer := 3;
    variable ok : boolean := true;
  begin
    -- "3": '1' is not '3', so 0; "001" is 1.
    ok := ok and f(integer'image(n)) = 0;
    ok := ok and f(integer'image(11)) = 3;
    ok := ok and f(v(2 to n + 1)) = 1;
    ok := ok and f(v) = 9;
    -- n = 3: v = "101" (5), two ones, s = -2: 500 + 20 + 2.
    ok := ok and g(n) = 522;
    n := 5;
    -- v = "10001" (17): 1700 + 20 + 2.
    ok := ok and g(n) = 1722;
    if ok then
      report "PASS";
    else
      report "FAIL" severity error;
    end if;
    wait;
  end process;
end architecture t;
