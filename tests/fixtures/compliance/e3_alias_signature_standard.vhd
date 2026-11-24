-- fsim: top=e3_alias_signature_standard(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3, 16.3: an alias designated by an identifier whose
-- name is an operator symbol denotes the STD.STANDARD operation its
-- signature selects (here the "+" of INTEGER and of REAL, and the "<" of
-- TIME), although other "+" overloads are visible; each alias is called
-- through its own designator.
package e3_alias_signature_standard_pkg is
    function "+"(l : integer; r : boolean) return integer;
end package;

package body e3_alias_signature_standard_pkg is
    function "+"(l : integer; r : boolean) return integer is
    begin
        if r then return l + 1; else return l; end if;
    end function;
end package body;

use work.e3_alias_signature_standard_pkg.all;
entity e3_alias_signature_standard is
end entity;

architecture test of e3_alias_signature_standard is
    alias plus_int is "+" [integer, integer return integer];
    alias plus_real is "+" [real, real return real];
    alias plus_bool is "+" [integer, boolean return integer];
    alias time_less is "<" [time, time return boolean];
begin
    process
    begin
        assert plus_int(2, 3) = 5 severity failure;
        assert plus_real(1.5, 2.0) = 3.5 severity failure;
        assert plus_bool(2, true) = 3 severity failure;
        assert time_less(1 ns, 2 ns) severity failure;
        assert not time_less(2 ns, 1 ns) severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
