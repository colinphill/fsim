-- fsim: top=m45_port_generic_actual_lengths_match(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Array actuals of the formal's length are converted to its subtype by
-- position (IEEE 1076-2019 6.5.6.2, 6.5.6.3, 14.3.x): a string literal, a
-- bit-string literal, a positional aggregate, an ascending constant of
-- other bounds, a qualified expression and a concatenation of an element,
-- a slice and an element all take a 4-element descending formal (F-K-V172 keeps them
-- legal). Verified on Vivado xsim 2025.2.1 (PASS).
entity m45_port_generic_actual_lengths_match_sub is
  generic (g : bit_vector(3 downto 0));
  port (a, b, c, d, e, f : in bit_vector(3 downto 0));
end entity;

architecture a of m45_port_generic_actual_lengths_match_sub is
begin
  process
  begin
    wait for 1 ns;
    assert g = "1100" report "g = " & to_string(g) severity failure;
    assert a = "0101" report "a = " & to_string(a) severity failure;
    assert b = "1010" report "b = " & to_string(b) severity failure;
    assert c = "1001" report "c = " & to_string(c) severity failure;
    assert d = "0011" and d(3) = '0' and d(0) = '1'
      report "d = " & to_string(d) severity failure;
    assert e = "0110" report "e = " & to_string(e) severity failure;
    assert f = "1001" report "f = " & to_string(f) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;

entity m45_port_generic_actual_lengths_match is
end entity;

architecture test of m45_port_generic_actual_lengths_match is
  constant up : bit_vector(1 to 4) := "0011";
begin
  u : entity work.m45_port_generic_actual_lengths_match_sub
    generic map (g => "1100")
    port map (a => "0101", b => x"A", c => ('1', '0', '0', '1'), d => up,
              e => bit_vector'("0110"), f => "1" & up(1 to 2) & '1');
end architecture;
