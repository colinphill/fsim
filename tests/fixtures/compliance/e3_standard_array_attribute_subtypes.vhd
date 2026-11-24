-- fsim: top=e3_standard_array_attribute_subtypes(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.2.3: A'ELEMENT and A'INDEX of a STD.STANDARD array type
-- (16.3: INTEGER_VECTOR is indexed by NATURAL, STRING by POSITIVE) are
-- subtype indications of the element type and the index subtype; a value of
-- that type is assigned to an object declared with them.
entity e3_standard_array_attribute_subtypes is
end entity;

architecture test of e3_standard_array_attribute_subtypes is
begin
    process
        variable i : integer_vector'index := 2;
        variable e : integer_vector'element := -7;
        variable c : string'element := 'q';
        variable p : string'index := 1;
        variable b : bit_vector'element := '1';
        variable failures : natural := 0;
    begin
        if i /= 2 or e /= -7 or c /= 'q' or p /= 1 or b /= '1' then
            failures := failures + 1;
        end if;
        if failures = 0 then
            report "PASS";
        else
            report "FAIL" severity failure;
        end if;
        wait;
    end process;
end architecture;
