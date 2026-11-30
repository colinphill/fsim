-- fsim: top=m42_qualified_character_array_literal(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.2, 9.3.5: a string literal qualified by a
-- one-dimensional array type of a character type (here a user array of
-- CHARACTER) is the value of that type whose elements are the literals its
-- characters denote; an unconstrained type mark takes the literal's
-- length. It is assigned, passed as an actual and compared.
-- Values verified on Vivado xsim 2025.2.1.
entity m42_qualified_character_array_literal is
end entity;

architecture test of m42_qualified_character_array_literal is
    type chars is array (positive range <>) of character;
    subtype chars2 is chars(1 to 2);
    function img(c : chars) return string is
        variable r : string(1 to c'length);
    begin
        for i in c'range loop
            r(i - c'low + 1) := c(i);
        end loop;
        return r;
    end function;
begin
    process
        constant c : chars := "cd";
        variable v : chars(1 to 2);
        variable w : chars2;
    begin
        v := chars'("ef");
        w := chars2'("gh");
        assert v = ('e', 'f') report "v" severity failure;
        assert w(2) = 'h' report "w" severity failure;
        assert img(chars'("ij")) = "ij" report "actual" severity failure;
        assert chars'("01") = ('0', '1') report "digits" severity failure;
        report "c=" & img(c) & " len=" & integer'image(c'length) & " v=" & img(v)
            & " w=" & img(w) & " q=" & img(chars'("kl"));
        report "PASS";
        wait;
    end process;
end architecture;
