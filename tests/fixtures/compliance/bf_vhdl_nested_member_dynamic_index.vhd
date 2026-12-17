-- fsim: top=bf_vhdl_nested_member_dynamic_index(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 8.4: an element nested below a record field of an
-- array element selected by a dynamic index (`v(i).f(3)(j)`,
-- `v(i).f(j)(j + 2)`) is written in that element of that field only, for
-- an ascending or descending array of records with or without a STRING
-- field, and read back from the same place; also when every index below
-- the field is static (`v(i).w(1)(2)`, `v(i).b(3)(4)`), and for a slice
-- below the field (`v(i).b(j)(3 downto 0)`), of variables and signals.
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
  type words is array (0 to 1) of bytes;
  type rec3 is record
    a : integer;
    b : bytes;
    w : words;
  end record;
  type rarr3 is array (3 to 6) of rec3;
  constant zero3 : rec3 := (0, (others => x"00"), (others => (others => x"00")));
  signal sg : rarr3 := (others => zero3);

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
    variable r3 : rarr3 := (others => zero3);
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
    r3(k).w(1)(2) := x"5A";
    r3(k + 1).b(3)(4) := '1';
    r3(k + 2).b(j)(3 downto 0) := "1010";
    r3(k - 1).w(1)(2)(4 downto 1) := x"F";
    sg(k).w(1)(2) <= x"5A";
    sg(k + 1).b(3)(4) <= '1';
    sg(k + 2).b(j)(3 downto 0) <= "1010";
    wait for 1 ns;
    check(img(r3(3).b) & img(r3(3).w(0)) & img(r3(3).w(1)), "000000" & "000000" & "001E00");
    check(img(r3(4).b) & img(r3(4).w(0)) & img(r3(4).w(1)), "000000" & "000000" & "005A00");
    check(img(r3(5).b) & img(r3(5).w(0)) & img(r3(5).w(1)), "000010" & "000000" & "000000");
    check(img(r3(6).b) & img(r3(6).w(0)) & img(r3(6).w(1)), "0A0000" & "000000" & "000000");
    check(img(sg(3).b) & img(sg(3).w(1)), "000000" & "000000");
    check(img(sg(4).b) & img(sg(4).w(1)), "000000" & "005A00");
    check(img(sg(5).b) & img(sg(5).w(1)), "000010" & "000000");
    check(img(sg(6).b) & img(sg(6).w(1)), "0A0000" & "000000");
    report "PASS";
    wait;
  end process;
end architecture;
