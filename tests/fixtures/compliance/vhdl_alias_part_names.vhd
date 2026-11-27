-- fsim: top=vhdl_alias_part_names(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2, 8.3, 8.4, 8.5: an object alias of an element or a
-- slice of an object denotes that part of the object, so an indexed name, a
-- slice name or a selected name whose prefix is the alias (or an alias of
-- the alias) denotes the corresponding part of the aliased name, for reads
-- and for writes, of signals and variables, also for an alias declared in a
-- package. An alias with a subtype indication views the part with its own
-- index range (positional correspondence). An alias of a package denotes
-- the package and no object (6.6.3). Expected values from the LRM. Vivado xsim 2025.2.1
-- fails two checks against 6.6.2: it writes `rr.g` into recs(1).f(0)
-- (recs(1).f = "1001", recs(1).g = '0') and drops the write through VB, an
-- alias of an alias of a variable slice (v = "0010"); every other check
-- passes there.
package vhdl_alias_part_names_pkg is
    signal ps : bit_vector(7 downto 0) := (others => '0');
    alias pa is ps(5 downto 2);
    constant pc : integer := 11;
end package;

use work.vhdl_alias_part_names_pkg;

entity vhdl_alias_part_names is
end entity;

architecture test of vhdl_alias_part_names is
    type rec is record
        f : bit_vector(3 downto 0);
        g : bit;
    end record;
    type recs_t is array (0 to 2) of rec;
    signal sig : bit_vector(3 downto 0) := "0000";
    signal r : rec := (f => "0000", g => '0');
    signal recs : recs_t := (others => (f => "0000", g => '0'));
    signal a2 : bit_vector(1 to 10) := "0000100000";
    alias a is sig(2 downto 1);
    alias lo is a;
    alias rf is r.f;
    alias rr is recs(1);
    alias b4l : bit_vector(1 to 4) is a2(5 to 8);
    alias pk is work.vhdl_alias_part_names_pkg;
begin
    a(1) <= '1';
    rf(2) <= '1';
    rr.f(3) <= '1';
    rr.g <= '1';
    vhdl_alias_part_names_pkg.pa(3) <= '1';
    process
        variable v : bit_vector(3 downto 0) := "0000";
        alias va is v(3 downto 1);
        alias vb is va(2 downto 2);
    begin
        va(1) := '1';
        vb(2) := '1';
        lo(2) <= '1';
        b4l <= "0110";
        wait for 1 ns;
        assert sig = "0110" severity failure;
        assert a = "11" and a(2) = '1' and a(2 downto 1) = "11" severity failure;
        assert lo(1) = '1' severity failure;
        assert r.f = "0100" and rf(2) = '1' severity failure;
        assert recs(1).f = "1000" and recs(1).g = '1' and rr.g = '1' severity failure;
        assert recs(0).f = "0000" and recs(2).g = '0' severity failure;
        assert v = "0110" and va(2) = '1' and vb(2) = '1' severity failure;
        assert vhdl_alias_part_names_pkg.ps = "00001000" severity failure;
        assert vhdl_alias_part_names_pkg.pa(3) = '1' severity failure;
        assert a2 = "0000011000" severity failure;
        assert b4l(2) = '1' and b4l(1) = '0' severity failure;
        assert b4l'left = 1 severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
