-- fsim: top=e3_alias_signature_operator(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3: an alias designated by an operator symbol denotes the
-- one operation its signature selects: the STD.STANDARD "+" of INTEGER and of
-- REAL (16.3), an operation a type declaration implicitly declares (5.2.6,
-- 9.2) and an explicit overload; each is called as an operator.
package e3_alias_signature_operator_pkg is
    function "-"(l : integer; r : boolean) return integer;
    function "-"(l : integer; r : bit) return integer;
end package;

package body e3_alias_signature_operator_pkg is
    function "-"(l : integer; r : boolean) return integer is
    begin
        if r then return l - 1; else return l; end if;
    end function;
    function "-"(l : integer; r : bit) return integer is
    begin
        if r = '1' then return l - 10; else return l; end if;
    end function;
end package body;

entity e3_alias_signature_operator is
end entity;

architecture test of e3_alias_signature_operator is
    use work.e3_alias_signature_operator_pkg.all;
    type color is (red, green, blue);
    alias "+" is std.standard."+" [integer, integer return integer];
    alias "+" is std.standard."+" [real, real return real];
    -- COLOR's "=" is implicitly declared here (5.2.6), not in STD.STANDARD.
    alias "=" is "=" [color, color return boolean];
    alias "-" is work.e3_alias_signature_operator_pkg."-" [integer, boolean return integer];
begin
    process
    begin
        assert 2 + 3 = 5 severity failure;
        assert 1.5 + 2.0 = 3.5 severity failure;
        assert red = red severity failure;
        assert not (red = blue) severity failure;
        assert 5 - true = 4 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
