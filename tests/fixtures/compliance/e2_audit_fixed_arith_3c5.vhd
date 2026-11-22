-- fsim: top=e2_audit_fixed_arith_3c5(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_SFIXED (ufixed) and TO_UFIXED (sfixed)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3c5 is
end entity;

architecture test of e2_audit_fixed_arith_3c5 is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable un : unsigned(3 downto 0);
        variable sg : signed(3 downto 0);
        variable sv : std_ulogic_vector(3 downto 0);
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable c89 : sfixed(4 downto -2);
        variable c90 : ufixed(3 downto -2);
    begin
        un := "1011"; sg := "1011"; sv := "1011"; uf := "010110"; sf := "101010";
        -- to_sfixed(uf): body :2770-2783 ufixed(3 downto -2)=5.5 -> sfixed one bit wider, sign bit '0' -> 0010110 (5.5)
        c89 := to_sfixed(uf);
        check(std_logic_vector(c89) = "0010110", "to_sfixed(uf) got " & to_string(c89));
        -- to_ufixed(sfixed) (body :283-300) is local to the package body, not declared in fixed_generic_pkg:
        -- a user call is illegal (no visible function), so it is not audited here.
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
