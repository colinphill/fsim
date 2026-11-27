-- fsim: top=vhdl_record_conversion_2019_20261126(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 9.3.6: two record types are closely related when each
-- element has a matching element (9.2.3: the same simple name) in the other
-- type with closely related types; the conversion gives each element of the
-- result the value of the matching element of the operand. Expected values
-- from the LRM, not verified on a commercial simulator (Vivado xsim
-- 2025.2.1 does not implement record conversion, VRFC 10-3167).
entity vhdl_record_conversion_2019_20261126 is
end entity;

architecture sim of vhdl_record_conversion_2019_20261126 is
    type r1 is record
        a : integer;
        b : bit;
        c : bit_vector(3 downto 0);
    end record;
    type r2 is record
        c : bit_vector(3 downto 0);
        a : integer;
        b : bit;
    end record;
begin
    test : process
        variable x : r1 := (a => 17, b => '1', c => "1001");
        variable y : r2;
        variable z : r1;
    begin
        y := r2(x);
        assert y.a = 17 and y.b = '1' and y.c = "1001"
            report "r2(x) gave " & integer'image(y.a) & " " & bit'image(y.b)
                & " " & to_string(y.c)
            severity failure;
        y.a := -4;
        z := r1(y);
        assert z.a = -4 and z.b = '1' and z.c = "1001"
            report "r1(y) gave " & integer'image(z.a) & " " & bit'image(z.b)
                & " " & to_string(z.c)
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
