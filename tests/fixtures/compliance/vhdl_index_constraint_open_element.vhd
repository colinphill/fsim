-- fsim: top=vhdl_index_constraint_open_element(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 6.3: a partially constrained array subtype whose
-- index is left open (`A2(open)(7 downto 0)`) takes an index constraint
-- after its type mark; a range constraint is no index constraint. Expected
-- values from the LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_index_constraint_open_element is
end entity;

architecture test of vhdl_index_constraint_open_element is
    type a2 is array (natural range <>) of bit_vector;
    subtype x is a2(open)(7 downto 0);
    subtype y is x(0 to 3);
    type int is range 0 to 9;
    subtype small is int range 0 to 3;
    signal sy : y;
begin
    process
    begin
        assert sy'length = 4 and sy(0)'length = 8 severity failure;
        assert small'high = 3 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
