-- fsim: top=bf_vhdl_null_named_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.3, 9.3.3.3: a range written as a name (`cs'range`, a
-- subtype name, `x'range`) has the direction of the range it names, also
-- when that range is null (`1 to 0`): an object declared with it is null,
-- and an aggregate whose one choice is such a range is the null string.
entity bf_vhdl_null_named_range is
  generic (n : natural := 0);
end entity;

architecture sim of bf_vhdl_null_named_range is
  subtype s0 is string(1 to n);
  subtype idx is integer range 1 to n;
  constant cs : string := "";
  constant cn : string(1 to n) := (others => 'c');
  signal y : string(cs'range);
  signal yb : bit_vector(cs'range);
  signal z : string(cn'range);
begin
  process
    variable a : string(1 to n) := (s0'range => 'a');
    variable b : string(1 to n) := (cn'range => 'b');
    variable c : string(1 to n) := (idx => 'c');
    variable d : s0 := (s0'reverse_range => 'd');
    variable e : string(idx) := (idx => 'e');
    variable ok : boolean := true;
  begin
    ok := ok and y'length = 0 and yb'length = 0 and z'length = 0;
    ok := ok and a = "" and b = "" and c = "" and d = "" and e = "";
    a := (a'range => 'x');
    ok := ok and a'length = 0;
    if ok then
      report "PASS";
    else
      report "FAIL";
    end if;
    wait;
  end process;
end architecture;
