-- fsim: top=e2_audit_fixed_arith_1c(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (to_real of unary - and abs of sfixed (result must keep the growth bit)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_1c is
end entity;

architecture test of e2_audit_fixed_arith_1c is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable sa : sfixed(3 downto -2);
        variable sc : sfixed(-1 downto -4);
        variable sd : sfixed(1 downto 1);
        variable se : sfixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable sg : sfixed(2 downto -3);
    begin
        sa := "010110";  -- value 5.5
        sc := "1011";  -- value -0.3125
        sd := "1";  -- value -2.0
        se := "100000";  -- value -8.0
        sf := "111111";  -- value -0.25
        sg := "011111";  -- value 3.875
        -- to_real(-sa) = -5.5: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sa) = -5.5, "to_real(-sa) got " & real'image(to_real(-sa)));
        -- to_real(abs sa) = 5.5: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sa) = 5.5, "to_real(abs sa) got " & real'image(to_real(abs sa)));
        -- to_real(-sc) = 0.3125: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sc) = 0.3125, "to_real(-sc) got " & real'image(to_real(-sc)));
        -- to_real(abs sc) = 0.3125: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sc) = 0.3125, "to_real(abs sc) got " & real'image(to_real(abs sc)));
        -- to_real(-sd) = 2.0: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sd) = 2.0, "to_real(-sd) got " & real'image(to_real(-sd)));
        -- to_real(abs sd) = 2.0: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sd) = 2.0, "to_real(abs sd) got " & real'image(to_real(abs sd)));
        -- to_real(-se) = 8.0: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-se) = 8.0, "to_real(-se) got " & real'image(to_real(-se)));
        -- to_real(abs se) = 8.0: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs se) = 8.0, "to_real(abs se) got " & real'image(to_real(abs se)));
        -- to_real(-sf) = 0.25: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sf) = 0.25, "to_real(-sf) got " & real'image(to_real(-sf)));
        -- to_real(abs sf) = 0.25: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sf) = 0.25, "to_real(abs sf) got " & real'image(to_real(abs sf)));
        -- to_real(-sg) = -3.875: body :418-435 grows one bit, so -(most negative) stays positive; to_real body :3144-3173
        check(to_real(-sg) = -3.875, "to_real(-sg) got " & real'image(to_real(-sg)));
        -- to_real(abs sg) = 3.875: body :399-416 grows one bit; to_real body :3144-3173
        check(to_real(abs sg) = 3.875, "to_real(abs sg) got " & real'image(to_real(abs sg)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
