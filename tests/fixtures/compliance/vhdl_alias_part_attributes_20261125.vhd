-- fsim: top=vhdl_alias_part_attributes(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.3, 6.6.1 c) and d), 6.6.2: the attributes of an alias of
-- a part of an object (a slice) are those of the aliased part, as for the
-- object a slice names: A'LEFT, 'RIGHT, 'HIGH, 'LOW, 'LENGTH, 'ASCENDING, 'RANGE.
-- Verified on Vivado xsim 2025.2.1.
entity vhdl_alias_part_attributes is end;
architecture t of vhdl_alias_part_attributes is
  signal sig : bit_vector(3 downto 0) := "0110";
  type rv is array (0 to 3) of real;
  signal rs : rv := (1.0, 2.0, 3.0, 4.0);
  alias a is sig(2 downto 1);
  alias ra is rs(1 to 2);
  signal fail : boolean := false;
begin
  process
    variable n : integer := 0;
  begin
    assert a'left = 2 report "left" severity failure;
    assert a'right = 1 report "right" severity failure;
    assert a'high = 2 report "high" severity failure;
    assert a'low = 1 report "low" severity failure;
    assert a'length = 2 report "length" severity failure;
    assert a'ascending = false report "asc" severity failure;
    for i in a'range loop n := n + i; end loop;
    assert n = 3 report "range" severity failure;
    assert ra'left = 1 report "rleft" severity failure;
    assert ra'length = 2 report "rlength" severity failure;
    assert ra(1) = 2.0 report "ra1" severity failure;
    assert a'subtype'left = 2 report "subtype left" severity failure;
    assert integer'image(a'left) = "2" report "image" severity failure;
    report "PASS"; wait;
  end process;
end;
