-- fsim: top=vb3_viewed_alias_indexed_targets(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.2, 8.4, 8.5, 10.5.2.1, 10.6.2.1, 6.5.7.1: an object
-- alias whose subtype indication imposes its own index ranges views the
-- aliased object (or part) by position: its element at index i is the
-- object's element at the same position from the left, so an indexed name
-- or a slice of the alias, read or written, denotes that element of the
-- object (an alias of a slice, of a whole object, of a record element, of
-- an array element, of an unconstrained port, a view of a view; a static
-- or a dynamic index; an element of a slice of the alias). A port of a
-- block associated with a slice of a signal views it the same way with the
-- port's index range.
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- a2 x(7..4)="0100", b4l(2)='1'; a2v x="0011", vv(3)='1'; c s(4..7)="0100";
-- vw s="01001000", r.f="0001", m(1)="1000", q="0100", pv(2)='1'.
entity vb3_vw_sub is
    port (p : inout bit_vector);
end entity;

architecture a of vb3_vw_sub is
    alias pv : bit_vector(1 to 4) is p;
begin
    process
    begin
        pv(2) <= '1';
        wait for 1 ns;
        assert pv(2) = '1' and p(p'left - 1) = '1' severity failure;
        wait;
    end process;
end architecture;

entity vb3_viewed_alias_indexed_targets is
end entity;

architecture test of vb3_viewed_alias_indexed_targets is
    type rec is record
        f : bit_vector(7 downto 4);
        g : bit;
    end record;
    type arr is array (0 to 1) of bit_vector(0 to 3);
    signal x : bit_vector(7 downto 0) := x"00";
    alias b4l : bit_vector(1 to 4) is x(7 downto 4);
    signal y : bit_vector(7 downto 0) := x"00";
    alias y4l : bit_vector(1 to 4) is y(7 downto 4);
    signal s : bit_vector(7 downto 0) := x"00";
    alias sv : bit_vector(1 to 8) is s;
    alias sc : bit_vector(0 to 3) is sv(5 to 8);
    signal r : rec := (f => "0000", g => '0');
    alias rv : bit_vector(1 to 4) is r.f;
    signal m : arr := (others => "0000");
    alias mv : bit_vector(3 downto 0) is m(1);
    signal q : bit_vector(3 downto 0) := "0000";
    signal c : bit_vector(0 to 7) := x"00";
begin
    b4l(2) <= '1' after 1 ns;
    y4l(3 to 4) <= "11" after 1 ns;
    sv(2) <= '1';
    sc(0) <= '1';
    rv(4) <= '1';
    mv(3) <= '1';
    u : entity work.vb3_vw_sub port map (p => q);
    b : block
        port (v : out bit_vector(0 to 3));
        port map (v => c(4 to 7));
    begin
        v(1) <= '1' after 1 ns;
    end block;
    process
        variable vv : bit_vector(0 to 7) := x"00";
        alias va : bit_vector(10 downto 7) is vv(2 to 5);
        variable i : integer := 3;
    begin
        va(9) := '1';
        assert vv(3) = '1' and va(9) = '1' severity failure;
        va(i + 5) := '1';
        assert vv(4) = '1' and va(8) = '1' severity failure;
        wait for 2 ns;
        assert x = "01000000" and b4l(2) = '1' severity failure;
        assert y = "00110000" and y4l(3) = '1' severity failure;
        assert s = "01001000" severity failure;
        assert sv(2) = '1' and sc(0) = '1' and sv(i + 1) = '0' severity failure;
        assert r.f = "0001" and rv(4) = '1' and rv(i) = '0' severity failure;
        assert m(1) = "1000" and mv(3) = '1' and mv(i) = '1' severity failure;
        assert q = "0100" severity failure;
        assert c = "00000100" severity failure;
        -- An element of a slice of a view (the slice has the view's range).
        assert sv(1 to 2)(2) = '1' and sv(3 to 4)(4) = '0' severity failure;
        assert rv(3 to 4)(4) = '1' and rv(1 to 2)(2) = '0' severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
