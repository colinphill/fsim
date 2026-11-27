-- fsim: top=vhdl_alias_of_alias_index(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2: an object alias of an object alias denotes the object
-- the aliased alias denotes, so it is indexed, sliced, read, written and
-- given to attributes like the object. Expected values from the LRM; not
-- verified on another simulator.
entity vhdl_alias_of_alias_index is
end entity;

architecture sim of vhdl_alias_of_alias_index is
  signal s : bit_vector(3 downto 0) := "1010";
  alias sc is s;
  alias se is sc;
begin
  process
    variable v : integer_vector(1 to 3) := (10, 20, 30);
    alias c is v;
    alias e is c;
    alias f is e;
    variable str : string(1 to 4) := "wxyz";
    alias sa is str;
    alias sb is sa;
  begin
    assert e(2) = 20 severity failure;
    assert f(3) = 30 severity failure;
    assert e'length = 3 and e'left = 1 and f'high = 3 severity failure;
    e(1) := 11;
    assert v(1) = 11 and c(1) = 11 severity failure;
    assert e(2 to 3) = (20, 30) severity failure;
    assert sb(3) = 'y' and sb'length = 4 severity failure;
    assert se(1) = '1' and se(0) = '0' and se'left = 3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
