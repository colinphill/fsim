-- fsim: top=vhdl_expanded_name_signal_identity(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 12.3, 6.5.6.3, 6.5.7.1, 6.6.2, 11.2: an expanded name
-- (`pkg.sig`, `t.outer`) denotes the object declared in the region its
-- prefix names, even where a declaration of an inner region with the same
-- simple name hides that object from direct visibility. So a block port
-- associated with an expanded name reads or drives that object, not the
-- homograph of the enclosing region; and so do an entity port so
-- associated, a concurrent statement of a block reading the expanded name,
-- and an alias of it declared in the block.
-- Verified on Vivado xsim 2025.2.1: xelab crashes (SIGSEGV) on block ports
-- whose actuals are expanded names, so the block-port values were verified
-- with the same design written with entity instances in place of the
-- blocks (`pin`, `pout`, `ib`); the entity instance, the concurrent read
-- and the alias run on xsim as written here. Every check passes there.
package vhdl_expanded_name_signal_identity_pkg is
    signal sig : bit_vector(0 to 1) := "10";
    signal osig : bit := '1';
end package;

entity vhdl_expanded_name_signal_identity_echo is
    port (i : in bit; o : out bit);
end entity;

architecture a of vhdl_expanded_name_signal_identity_echo is
begin
    o <= i;
end architecture;

use work.vhdl_expanded_name_signal_identity_pkg;

entity vhdl_expanded_name_signal_identity is
end entity;

architecture t of vhdl_expanded_name_signal_identity is
    -- Homographs of the package's signals (the package itself is visible
    -- only by its name, 12.4).
    signal sig : bit_vector(0 to 1) := "01";
    signal osig : bit := '1';
    signal outer : bit := '1';
    signal drv : bit := '0';
    signal pin_i : bit_vector(0 to 1);
    signal ib_i, ob_read, ob_alias, ob_drv, inst_o : bit;
begin
    -- An input port associated with a package signal hidden by `sig`.
    pin : block
        port (i : in bit_vector(0 to 1));
        port map (i => vhdl_expanded_name_signal_identity_pkg.sig);
    begin
        pin_i <= i;
    end block;

    -- An output port driving the package signal, not the local `osig`.
    pout : block
        port (o : out bit := '1');
        port map (o => vhdl_expanded_name_signal_identity_pkg.osig);
    begin
        o <= '0' after 1 ns;
    end block;

    ob : block
        signal outer : bit := '0';
        signal drv : bit := '0';
        alias ao is t.outer;
    begin
        -- Ports associated with the architecture's signals that `outer`
        -- and `drv` of this block hide.
        ib : block
            port (i : in bit; o : out bit := '0');
            port map (i => t.outer, o => t.drv);
        begin
            ib_i <= i;
            o <= '1' after 1 ns;
        end block;
        u : entity work.vhdl_expanded_name_signal_identity_echo
            port map (i => t.outer, o => inst_o);
        ob_read <= t.outer;
        ob_alias <= ao;
        ob_drv <= drv;
    end block;

    check : process
    begin
        sig <= "00";
        wait for 3 ns;
        assert pin_i = "10"
            report "block input port read the local homograph of pkg.sig"
            severity failure;
        assert sig = "00" severity failure;
        assert osig = '1'
            report "block output port drove the local homograph of pkg.osig"
            severity failure;
        assert vhdl_expanded_name_signal_identity_pkg.osig = '0'
            report "block output port did not drive pkg.osig"
            severity failure;
        assert ib_i = '1'
            report "block input port t.outer read the inner outer"
            severity failure;
        assert drv = '1'
            report "block output port t.drv did not drive t.drv"
            severity failure;
        assert ob_drv = '0'
            report "block output port t.drv drove the inner drv"
            severity failure;
        assert inst_o = '1'
            report "entity port t.outer read the inner outer"
            severity failure;
        assert ob_read = '1'
            report "a read of t.outer in the block read the inner outer"
            severity failure;
        assert ob_alias = '1'
            report "alias of t.outer in the block denotes the inner outer"
            severity failure;
        report "PASS";
        wait;
    end process;
end architecture;
