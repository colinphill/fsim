-- fsim: top=m40_bodiless_string_result_attributes(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.3, 5.7, 8.4: an array attribute's prefix may be a
-- function call whose result is an array; 'LENGTH of the STRING TO_STRING
-- returns is the number of its characters, here of the image of 12345 and
-- of -7, and its elements are indexed within its range ('LEFT to
-- 'RIGHT). Values verified on Vivado xsim 2025.2.1.
entity m40_bodiless_string_result_attributes is
end entity;

architecture test of m40_bodiless_string_result_attributes is
begin
    process
        variable n : integer := 12345;
        variable m : integer := -7;
        variable k : integer;
    begin
        k := to_string(n)'length;
        assert k = 5 report "to_string(n)'length" severity failure;
        assert to_string(m)'length = 2 report "to_string(m)'length"
            severity failure;
        assert to_string(n)(to_string(n)'right) = '5'
            report "last character" severity failure;
        report "A " & integer'image(to_string(n)'length) & " "
            & integer'image(to_string(m)'length);
        report "PASS";
        wait;
    end process;
end architecture;
