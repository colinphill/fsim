-- fsim: top=e2_audit_fixed_arith_3e(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- BD2 E2 D-a2 audit of IEEE.FIXED_GENERIC_PKG (TO_UNSIGNED/TO_SIGNED (ufixed/sfixed), SATURATE).
-- Expected values are derived from the package body
-- third_party/ieee-derived/2008/ieee/fixed_generic_pkg-body.vhdl (IEEE 1076-2019 G.4);
-- each check's comment cites the body lines of the algorithm and the derivation.
-- The body is the formal definition: a native value that differs from it is a bug.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.fixed_float_types.all;
use ieee.fixed_pkg.all;
entity e2_audit_fixed_arith_3e is
end entity;

architecture test of e2_audit_fixed_arith_3e is

begin
    process
        variable ok : boolean := true;
        procedure check (cond : boolean; msg : string) is
        begin
            assert cond report msg severity error;
            if not cond then ok := false; end if;
        end procedure;
        variable uf : ufixed(3 downto -2);
        variable sf : sfixed(3 downto -2);
        variable tu4 : unsigned(3 downto 0);
        variable tu3 : unsigned(2 downto 0);
        variable tu2 : unsigned(1 downto 0);
        variable tu8 : unsigned(7 downto 0);
        variable ts4 : signed(3 downto 0);
        variable ts3 : signed(2 downto 0);
        variable ts2 : signed(1 downto 0);
        variable ts8 : signed(7 downto 0);
    begin
        uf := "010110"; sf := "101010";
        -- to_unsigned(uf=5.5, 4): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 0110
        tu4 := to_unsigned(uf, 4);
        check(std_logic_vector(tu4) = "0110", "to_unsigned(5.5,4) got " & to_string(std_logic_vector(tu4)));
        -- to_unsigned(uf=5.5, 3): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 110
        tu3 := to_unsigned(uf, 3);
        check(std_logic_vector(tu3) = "110", "to_unsigned(5.5,3) got " & to_string(std_logic_vector(tu3)));
        -- to_unsigned(uf=5.5, 2): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 11
        tu2 := to_unsigned(uf, 2);
        check(std_logic_vector(tu2) = "11", "to_unsigned(5.5,2) got " & to_string(std_logic_vector(tu2)));
        -- to_unsigned(uf=5.5, 8): body :3061-3073 to_uns(resize(arg, size-1, 0, saturate, round)) -> 00000110
        tu8 := to_unsigned(uf, 8);
        check(std_logic_vector(tu8) = "00000110", "to_unsigned(5.5,8) got " & to_string(std_logic_vector(tu8)));
        -- to_signed(sf=-5.5, 4): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 1010
        ts4 := to_signed(sf, 4);
        check(std_logic_vector(ts4) = "1010", "to_signed(-5.5,4) got " & to_string(std_logic_vector(ts4)));
        -- to_signed(sf=-5.5, 3): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 100
        ts3 := to_signed(sf, 3);
        check(std_logic_vector(ts3) = "100", "to_signed(-5.5,3) got " & to_string(std_logic_vector(ts3)));
        -- to_signed(sf=-5.5, 2): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 10
        ts2 := to_signed(sf, 2);
        check(std_logic_vector(ts2) = "10", "to_signed(-5.5,2) got " & to_string(std_logic_vector(ts2)));
        -- to_signed(sf=-5.5, 8): body :3088-3100 to_s(resize(arg, size-1, 0, saturate, round)) -> 11111010
        ts8 := to_signed(sf, 8);
        check(std_logic_vector(ts8) = "11111010", "to_signed(-5.5,8) got " & to_string(std_logic_vector(ts8)));
        if ok then report "PASS"; end if;
        wait;
    end process;
end architecture;
