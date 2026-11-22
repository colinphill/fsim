-- fsim: top=e2_audit_fixed_arith_4f(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (division / rem / mod by zero: the body reports (severity error) and returns saturate(result range)).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_4f is
end entity;

architecture test of e2_audit_fixed_arith_4f is
    function hiu (x : ufixed) return integer is begin return x'high; end function;
    function lou (x : ufixed) return integer is begin return x'low; end function;
    function his (x : sfixed) return integer is begin return x'high; end function;
    function los (x : sfixed) return integer is begin return x'low; end function;
begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable ua : ufixed(3 downto -2);
        variable uz : ufixed(2 downto -3);
        variable sa : sfixed(3 downto -2);
        variable sz : sfixed(2 downto -3);
        variable sb : sfixed(2 downto -1);
        variable r106 : ufixed(6 downto -5);
        variable r107 : ufixed(2 downto -3);
        variable r108 : ufixed(2 downto -3);
        variable r109 : sfixed(7 downto -4);
    begin
        ua := "010110";  -- 5.5
        uz := "000000";  -- 0.0
        sa := "101010";  -- -5.5
        sz := "000000";  -- 0.0
        sb := "0110";  -- 3.0
        -- ua / uz: body :617-621 rslv = 0: report error, result := saturate(result'high, result'low) (all ones) -> 111111111111 = 127.96875, range (6 downto -5)
        r106 := ua / uz;
        check(std_logic_vector(r106) = "111111111111" and hiu(ua / uz) = 6 and lou(ua / uz) = -5, "ua / uz got " & to_string(r106));
        -- ua rem uz: body :764-768 remainder(ufixed) by zero: report error, saturate (all ones); result (min(a,c) downto min(b,d)) -> 111111 = 7.875, range (2 downto -3)
        r107 := ua rem uz;
        check(std_logic_vector(r107) = "111111", "ua rem uz got " & to_string(r107));
        -- ua mod uz: body :841-852 modulo = remainder: by zero saturates -> 111111 = 7.875, range (2 downto -3)
        r108 := ua mod uz;
        check(std_logic_vector(r108) = "111111", "ua mod uz got " & to_string(r108));
        -- sa / sz: body :659-663 rslv = 0: report error, saturate (0111...1) -> 011111111111 = 127.9375, range (7 downto -4)
        r109 := sa / sz;
        check(std_logic_vector(r109) = "011111111111" and his(sa / sz) = 7 and los(sa / sz) = -4, "sa / sz got " & to_string(r109));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
