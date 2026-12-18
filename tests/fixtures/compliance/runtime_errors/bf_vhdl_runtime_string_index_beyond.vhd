-- fsim-expect-run: top=bf_vhdl_runtime_string_index_beyond std=2008
-- fsim-expect-text: index outside of the index range of a STRING
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: the index of an indexed name shall belong to the
-- prefix's index range. An unconstrained STRING formal has its actual's
-- range (4.2.2.2): index 8 of an actual "abc" indexed 5 to 7 lies past its
-- right bound, one position beyond its length, and is an error.
entity bf_vhdl_runtime_string_index_beyond is
end entity;

architecture t of bf_vhdl_runtime_string_index_beyond is
  function at(v : string; i : integer) return character is
  begin
    return v(i);
  end;
begin
  process
    variable s : string(5 to 7) := "abc";
    variable c : character;
  begin
    c := at(s, 7);
    assert c = 'c' severity failure;
    c := at(s, 8);
    report "index 8 was read: " & c;
    wait;
  end process;
end architecture;
