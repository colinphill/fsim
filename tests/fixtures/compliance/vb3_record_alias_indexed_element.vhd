-- fsim: top=vb3_record_alias_indexed_element(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.2, 8.3, 8.4: an object alias without a subtype
-- indication has the subtype of its name, so `a.f(i)` through an alias of
-- a whole record object (`alias ra is r`) or of a record part of an object
-- (`alias rr is recs(1)`) indexes element f of the record the alias denotes,
-- read and written.
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- rr.f(3) = '1', ra.f(2) = '1'.
entity vb3_record_alias_indexed_element is
end entity;

architecture test of vb3_record_alias_indexed_element is
    type rec is record
        f : bit_vector(3 downto 0);
        g : bit;
    end record;
    type recs_t is array (0 to 2) of rec;
    signal recs : recs_t := (others => (f => "1000", g => '1'));
    alias rr is recs(1);
    signal r : rec := (f => "0100", g => '0');
    alias ra is r;
    alias rf is r.f;
begin
    rr.f(0) <= '1' after 1 ns;
    ra.f(1) <= '1' after 1 ns;
    process
        variable v : rec := (f => "0000", g => '0');
        alias va is v;
        variable i : integer := 2;
    begin
        assert rr.f(3) = '1' severity failure;
        assert ra.f(2) = '1' and ra.f(i) = '1' and rf(2) = '1' severity failure;
        va.f(i) := '1';
        assert v.f = "0100" and va.f(2) = '1' severity failure;
        wait for 2 ns;
        assert recs(1).f = "1001" and recs(0).f = "1000" severity failure;
        assert r.f = "0110" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
