-- fsim: top=bf_protected_array_kept(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A protected object's private array kept by methods that never name it
-- (their write-back of an unchanged value, and their loads of it, are no
-- work), between methods that change it; the other method's arithmetic
-- meets 'U' operands.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity bf_protected_array_kept is
end entity;

architecture sim of bf_protected_array_kept is
  type store is protected
    procedure set(i : natural; v : integer);
    impure function get(i : natural) return integer;
    procedure bump(x : std_logic_vector);
    impure function count return integer;
  end protected;
  type store is protected body
    variable arr : integer_vector(0 to 7) := (others => 0);
    variable cnt : integer := 0;
    procedure set(i : natural; v : integer) is
    begin
      arr(i) := v;
    end procedure;
    impure function get(i : natural) return integer is
    begin
      return arr(i);
    end function;
    procedure bump(x : std_logic_vector) is
    begin
      cnt := cnt + to_integer(unsigned(x)) + 1;
    end procedure;
    impure function count return integer is
    begin
      return cnt;
    end function;
  end protected body;
  signal start : bit := '0';
begin
  start <= '1' after 1 ns;
  process
    variable s : store;
    variable u : std_logic_vector(3 downto 0);
    variable total : integer := 0;
  begin
    wait until start = '1';
    for k in 0 to 7 loop
      s.set(k, 10 * k + 3);
    end loop;
    -- (A second activation: its first write-back of arr follows the writes
    -- above.)
    wait for 1 ns;
    for k in 0 to 7 loop
      if k mod 2 = 0 then
        u := (others => 'U');
      else
        u := std_logic_vector(to_unsigned(k, 4));
      end if;
      s.bump(u);
      s.set(k, s.get(k) + 1);
    end loop;
    for k in 0 to 7 loop
      total := total + s.get(k);
    end loop;
    report "total=" & integer'image(total) & " count=" & integer'image(s.count);
    assert total = 8 * 3 + 10 * 28 + 8 report "wrong total" severity failure;
    assert s.count = 1 + 3 + 5 + 7 + 8 report "wrong count" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
