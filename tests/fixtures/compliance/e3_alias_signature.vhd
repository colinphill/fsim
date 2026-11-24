-- fsim: top=e3_alias_signature(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3: the signature of a subprogram alias selects exactly
-- one subprogram of the overload set its name denotes, whether an explicit
-- overload or an implicitly declared operation (5.2.6, 9.2); each alias is
-- called through its own designator. (STANDARD operations: the
-- e3_alias_signature_operator and e3_alias_signature_standard fixtures.)
package e3_alias_signature_pkg is
    function pick(x : integer) return integer;
    function pick(x : boolean) return integer;
    function pick(x : bit) return integer;
end package;

package body e3_alias_signature_pkg is
    function pick(x : integer) return integer is
    begin
        return x + 100;
    end function;
    function pick(x : boolean) return integer is
    begin
        if x then return 1; else return 0; end if;
    end function;
    function pick(x : bit) return integer is
    begin
        if x = '1' then return 11; else return 10; end if;
    end function;
end package body;

use work.e3_alias_signature_pkg.all;
entity e3_alias_signature is
end entity;

architecture test of e3_alias_signature is
    type color is (red, green, blue);
    -- An explicit overload: only the boolean one.
    alias pick_bool is pick [boolean return integer];
    alias pick_bit is pick [bit return integer];
    -- Implicit operations of an enumeration type (5.2.6, 9.2).
    alias color_eq is "=" [color, color return boolean];
    alias color_img is to_string [color return string];
    alias color_max is maximum [color, color return color];
begin
    process
    begin
        assert pick_bool(true) = 1 severity failure;
        assert pick_bool(false) = 0 severity failure;
        assert pick_bit('1') = 11 severity failure;
        assert color_eq(red, red) severity failure;
        assert not color_eq(red, blue) severity failure;
        assert color_img(green) = "green" severity failure;
        assert color_max(red, blue) = blue severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
