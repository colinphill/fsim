-- fsim: top=vb3b_library_alias(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.1, 6.6.3, 8.3, 13.2: a library is a named entity, and
-- an alias of it (`alias l is work;`; 6.6.1 excludes only labels, loop
-- parameters and generate parameters) is a nonobject alias whose simple
-- name, as the prefix of an expanded name, denotes the library: `l.pkg.c`
-- is C of the library's package PKG, also through an alias of the alias.
-- Not verified on a commercial simulator: Vivado xsim 2025.2.1 accepts
-- `alias l is work;` but rejects `l.vb3b_library_alias_pkg.pc` (VRFC
-- 10-2987, it looks for a library named l); the expected values follow
-- from the clauses above (lead decision 11-25: legal).
package vb3b_library_alias_pkg is
  constant pc : integer := 11;
end package;

entity vb3b_library_alias is
end entity;

architecture a of vb3b_library_alias is
  alias l is work;
  alias l2 is l;
  alias s is std.standard;
  constant c : s.integer := 3;
begin
  process
  begin
    assert c = 3 severity failure;
    assert l.vb3b_library_alias_pkg.pc = 11 severity failure;
    assert l2.vb3b_library_alias_pkg.pc = 11 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
