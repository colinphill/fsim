-- fsim: top=vhdl_subtype_attribute_value_functions(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2: O'SUBTYPE denotes the subtype of the object O, and
-- a value or position function of a subtype (T'IMAGE(X), T'VALUE(X),
-- T'POS(X), T'VAL(X), T'SUCC(X), T'PRED(X), T'LEFTOF(X), T'RIGHTOF(X)) takes
-- its parameter in parentheses after the attribute name: O'SUBTYPE'IMAGE(X)
-- is the image of X, not an element of a string. Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (prints PASS).
entity vhdl_subtype_attribute_value_functions is
end entity;

architecture test of vhdl_subtype_attribute_value_functions is
    signal v : integer range 0 to 15 := 7;
    type colour is (red, green, blue);
begin
    process
        variable x : colour := green;
    begin
        wait for 1 ns;
        assert v'subtype'image(v) = "7" severity failure;
        assert v'subtype'image(3) = "3" severity failure;
        assert x'subtype'image(x) = "green" severity failure;
        assert x'subtype'value("blue") = blue severity failure;
        assert x'subtype'pos(x) = 1 severity failure;
        assert x'subtype'val(2) = blue severity failure;
        assert x'subtype'succ(x) = blue severity failure;
        assert x'subtype'pred(x) = red severity failure;
        assert x'subtype'leftof(x) = red severity failure;
        assert x'subtype'rightof(x) = blue severity failure;
        assert v'subtype'high = 15 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
