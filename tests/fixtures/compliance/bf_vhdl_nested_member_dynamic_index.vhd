-- fsim: top=bf_vhdl_nested_member_dynamic_index(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 8.4: an element nested below a record field of an
-- array element selected by a dynamic index (`v(i).f(3)(j)`,
-- `v(i).f(j)(j + 2)`) is written in that element of that field only, for
-- an ascending or descending array of records with or without a STRING
-- field, and read back from the same place.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_nested_member_dynamic_index is
end entity;

architecture sim of bf_vhdl_nested_member_dynamic_index is
  type bytes is array (1 to 3) of std_logic_vector(7 downto 0);
  type rec is record
    a : integer;
    b : bytes;
    s : string(1 to 4);
  end record;
  type rarr is array (natural range <>) of rec;
  type rec2 is record
    a : integer;
    b : bytes;
  end record;
  type rarr2 is array (6 downto 3) of rec2;

  function img(b : bytes) return string is
  begin
    return to_hstring(b(1)) & to_hstring(b(2)) & to_hstring(b(3));
  end function;

  procedure check(got, want : string) is
  begin
    assert got = want report "got " & got & " want " & want severity failure;
  end procedure;
begin
  process
    variable rs : rarr(3 to 6) := (others => (0, (others => x"00"), "...."));
    variable r2 : rarr2 := (others => (0, (others => x"00")));
    variable j : integer := 1;
    variable k : integer := 4;
  begin
    rs(k + 2).b(3)(j) := '1';
    rs(k + 1).b(j)(j + 2) := '1';
    rs(4).b(j + 1)(3) := '1';
    rs(k - 1).b(j + 2)(7) := '1';
    r2(k + 2).b(3)(j) := '1';
    r2(k + 1).b(j)(j + 2) := '1';
    r2(4).b(j + 1)(3) := '1';
    r2(k - 1).b(j + 2)(7) := '1';
    check(img(rs(3).b) & img(rs(4).b) & img(rs(5).b) & img(rs(6).b),
      "000080" & "000800" & "080000" & "000002");
    check(img(r2(3).b) & img(r2(4).b) & img(r2(5).b) & img(r2(6).b),
      "000080" & "000800" & "080000" & "000002");
    for i in 3 to 6 loop
      check(integer'image(rs(i).a) & rs(i).s & integer'image(r2(i).a), "0....0");
    end loop;
    assert rs(k + 2).b(3)(j) = '1' and rs(k + 1).b(j)(j + 2) = '1'
      and rs(k + 1).b(j)(j + 1) = '0' and r2(k + 2).b(3)(j) = '1'
      and r2(k - 1).b(j + 2)(7) = '1'
      report "read back" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
