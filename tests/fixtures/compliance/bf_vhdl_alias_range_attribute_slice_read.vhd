-- fsim: top=bf_vhdl_alias_range_attribute_slice_read(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A slice by another object's 'RANGE of an alias declared without a subtype
-- indication has the aliased object's index range (6.6.2, 8.5): an
-- in-range slice reads its elements.
entity bf_vhdl_alias_range_attribute_slice_read is
end entity;

architecture sim of bf_vhdl_alias_range_attribute_slice_read is
begin
  process
    variable vb : bit_vector(1 to 8) := "10110100";
    variable vs : string(1 to 8) := "abcdefgh";
    variable x24 : bit_vector(2 to 4);
    variable r3 : bit_vector(1 to 3);
    alias au : bit_vector is vb;
    alias asu : string is vs;
    variable ok : boolean := true;
    procedure check(cond : boolean; msg : string) is
    begin
      if not cond then
        report "FAIL: " & msg severity error;
        ok := false;
      end if;
    end procedure;
  begin
    check(au(x24'range) = "011", "alias slice relation");
    r3 := au(x24'range);
    check(r3 = "011", "alias slice assignment");
    check(asu(x24'range) = "bcd", "string alias slice");
    if ok then
      report "PASS" severity note;
    end if;
    wait;
  end process;
end architecture;
