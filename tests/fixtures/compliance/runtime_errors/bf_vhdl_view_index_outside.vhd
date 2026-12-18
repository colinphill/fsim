-- fsim-expect-run: top=bf_vhdl_view_index_outside std=2008
-- fsim-expect-text: index outside of the index range of a STRING
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: the index of an indexed name shall belong to the
-- prefix's index range; an alias with a subtype indication has its own
-- (6.6.2). Index 7 of a view `string(6 downto 1)` of an actual whose own
-- range holds 7 (7 downto 2) is an error.
entity bf_vhdl_view_index_outside is
end entity;

architecture t of bf_vhdl_view_index_outside is
  function at(v : string; i : integer) return character is
    alias a : string(v'length downto 1) is v;
  begin
    return a(i);
  end;
begin
  process
    variable d : string(7 downto 2) := "abc;de";
    variable c : character;
  begin
    c := at(d, 7);
    report "index 7 was read: " & c;
    wait;
  end process;
end architecture;
