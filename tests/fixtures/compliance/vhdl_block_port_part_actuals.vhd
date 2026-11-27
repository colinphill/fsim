-- fsim: top=vhdl_block_port_part_actuals(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.3, 6.5.7.1, 11.2: an output port of a block statement
-- associated with a slice or an element of a signal drives that part of the
-- signal, by position or by name, also in a for-generate block whose actual
-- depends on the generate parameter, through an indexed or slice target of
-- an unconstrained port (whose index range is the actual's), and through a
-- port of a nested block associated with such a port. A port whose subtype
-- has its own index range views the part positionally (assignments are
-- element by element, 10.5.2.1). Every check passes on Vivado xsim 2025.2.1.
entity vhdl_block_port_part_actuals is
end entity;

architecture test of vhdl_block_port_part_actuals is
    signal s : bit_vector(0 to 7) := x"AC";
    signal t : bit_vector(0 to 7) := x"00";
    signal u : bit_vector(0 to 7) := x"00";
    signal n : bit_vector(0 to 7) := x"00";
begin
    positional : block
        port (v : out bit_vector(0 to 3); w : out bit);
        port map (s(0 to 3), s(5));
    begin
        v <= "0011" after 5 ns;
        w <= '0' after 5 ns;
    end block;

    g : for i in 0 to 1 generate
        b : block
            port (v : out bit_vector(0 to 1));
            port map (v => t(2 * i to 2 * i + 1));
        begin
            v <= "10" after 5 ns;
            process
            begin
                wait for 7 ns;
                assert v(0) = '1' and v(1) = '0' severity failure;
                wait;
            end process;
        end block;
    end generate;

    indexed : block
        port (v : out bit_vector);
        port map (v => u(4 to 7));
    begin
        v(5) <= '1' after 5 ns;
        v(6 to 7) <= "01" after 5 ns;
    end block;

    outer : block
        port (ov : out bit_vector);
        port map (ov => n(2 to 5));
    begin
        inner : block
            port (iv : out bit_vector);
            port map (iv => ov);
        begin
            iv <= "1001" after 5 ns;
        end block;
    end block;

    process
    begin
        wait for 8 ns;
        assert s = "00111000" severity failure;
        assert t = "10100000" severity failure;
        assert u = "00000101" severity failure;
        assert n = "00100100" severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
