-- fsim: top=m45_extended_identifier_alias(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.6.2: an extended identifier is distinct from
-- every basic identifier, so the object alias \al\ of s2 and the signal al
-- are two named entities of one declarative region: each name denotes its
-- own object, read and written. F-K-V155. Vivado xsim 2025.2.1 passes.
entity m45_extended_identifier_alias is
end entity m45_extended_identifier_alias;

architecture t of m45_extended_identifier_alias is
  signal al : bit_vector(3 downto 0) := "0101";
  signal s2 : bit_vector(3 downto 0) := "1100";
  alias \al\ : bit_vector(3 downto 0) is s2;
  alias \AL\ : bit is al(3);
begin
  process
  begin
    wait for 1 ns;
    assert al = "0101" and \al\ = "1100" and \AL\ = '0'
      report "FAIL: reads at 1 ns" severity failure;
    \al\(0) <= '1';
    wait for 1 ns;
    assert s2 = "1101" and al = "0101" and \al\ = "1101"
      report "FAIL: write through the alias" severity failure;
    report "PASS";
    wait;
  end process;
end architecture t;
