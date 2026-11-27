-- fsim: top=vb3_entity_prefix_architecture_declaration(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008/2019 8.3, 12.3: within an architecture body, an expanded
-- name whose prefix denotes the corresponding entity declaration selects a
-- declaration of the entity (a port, a generic, an entity declarative item)
-- or of the architecture body itself, also inside nested blocks and as a
-- block port's actual; a nested block's homograph does not hide it there.
-- Vivado xsim 2025.2.1 cannot run the architecture-declaration cases: xvhdl
-- --2008 analyzes them, xelab stops with VRFC 10-2990 "'outer' is not
-- declared in '<entity>'" or a SIGSEGV. Their expected values follow from
-- 1076-2008 8.3 ("An expanded name denotes a named entity declared
-- immediately within an architecture body if the prefix denotes the entity
-- declaration corresponding to the architecture body ... only allowed
-- within the architecture body") and 12.3 (visible by selection); the
-- entity-declaration cases (ec, g) pass on xsim.
entity vb3_entity_prefix_architecture_declaration is
    generic (g : integer := 4);
    constant ec : integer := 7;
end entity;

architecture t of vb3_entity_prefix_architecture_declaration is
    signal outer : bit := '1';
    constant ac : integer := 3;
begin
    ob : block
        signal outer : bit := '0';
        constant ac : integer := 30;
    begin
        ib : block
            port (i : in bit);
            port map (i => vb3_entity_prefix_architecture_declaration.outer);
        begin
            process
            begin
                wait for 1 ns;
                assert i = '1' severity failure;
                assert vb3_entity_prefix_architecture_declaration.outer = '1' severity failure;
                assert vb3_entity_prefix_architecture_declaration.ac = 3 severity failure;
                assert vb3_entity_prefix_architecture_declaration.ec = 7 severity failure;
                assert vb3_entity_prefix_architecture_declaration.g = 4 severity failure;
                assert outer = '0' and ac = 30 severity failure;
                report "PASS";
                wait;
            end process;
        end block;
    end block;
end architecture;
