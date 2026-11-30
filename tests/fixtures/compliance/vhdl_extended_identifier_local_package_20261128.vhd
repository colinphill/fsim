-- fsim: top=vhdl_extended_identifier_local_package_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3, 12.3, 4.7: a package declared in an architecture
-- declares \s\ and \t\; the architecture declares s and t after it. \s\ and
-- s are different identifiers, so neither declaration is a homograph of the
-- other, lp.\s\ selects the package's declaration and s the architecture
-- signal (8.3, 12.4), and a use clause of the package makes \t\ directly
-- visible beside the architecture's t (12.4). Vivado xsim 2025.2.1 does not
-- simulate a package declared in an architecture body (XSIM 43-4187); the
-- values are those the LRM rules above give.
entity vhdl_extended_identifier_local_package_20261128 is
end entity;

architecture sim of vhdl_extended_identifier_local_package_20261128 is
  package lp is
    constant \s\ : bit := '1';
    constant \t\ : integer := 70;
  end package;
  use lp.all;
  signal s : bit := '0';
  constant t : integer := 3;
begin
  process
  begin
    wait for 1 ns;
    assert s = '0' report "FAIL: signal s" severity failure;
    assert lp.\s\ = '1' report "FAIL: lp.\s\" severity failure;
    assert t = 3 report "FAIL: constant t" severity failure;
    assert \t\ = 70 report "FAIL: package \t\" severity failure;
    report "s=" & bit'image(s) & bit'image(lp.\s\) & " t="
      & integer'image(t) & integer'image(\t\);
    report "PASS";
    wait;
  end process;
end architecture;
