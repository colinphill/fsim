-- fsim: top=vhdl_integer_physical_attribute_relations_20261126(rtl) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- The value of a scalar attribute of an integer or physical type (T'LOW,
-- T'PRED(X), IEEE 1076-2008 16.2.2) is a value of that type, ordered by the
-- predefined relational operators as integers are (9.2.3): INTEGER'LOW and
-- TIME'LOW are negative (5.2.3.1, 5.2.4.2, 16.3), so they are less than
-- zero, and so are the values computed from them.
entity vhdl_integer_physical_attribute_relations_20261126 is
end entity;

architecture rtl of vhdl_integer_physical_attribute_relations_20261126 is
begin
  process
  begin
    assert time'low < 0 fs report "time'low < 0 fs" severity failure;
    assert time'low <= 0 fs report "time'low <= 0 fs" severity failure;
    assert 0 fs > time'low report "0 fs > time'low" severity failure;
    assert integer'low < 0 report "integer'low < 0" severity failure;
    assert integer'low < 5 report "integer'low < 5" severity failure;
    assert integer'low < integer'high report "integer'low < integer'high" severity failure;
    assert not (integer'low > 0) report "not integer'low > 0" severity failure;
    assert integer'pred(0) < 0 report "integer'pred(0) < 0" severity failure;
    assert integer'low / 2 < 0 report "integer'low / 2 < 0" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
