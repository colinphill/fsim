-- fsim: top=m45_extended_identifier_physical_units(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4, 5.2.4: u, \u\ and \U\ are three units of one
-- physical type (F-K-V162: they were one decoded name: a duplicate unit,
-- then a duplicate local, then u denoting \u\). 'IMAGE gives the primary
-- unit (16.2.2). Verified on Vivado xsim 2025.2.1: u=1 eu=10 big=100
-- x=200 img=200 u, PASS.
entity m45_extended_identifier_physical_units is
end entity;

architecture a of m45_extended_identifier_physical_units is
  type dist is range 0 to 1000000 units
    u;
    \u\ = 10 u;
    \U\ = 100 u;
  end units;
  constant x : dist := 2 \U\;
begin
  process
  begin
    assert dist'pos(u) = 1 report "u" severity failure;
    assert dist'pos(\u\) = 10 report "\u\" severity failure;
    assert dist'pos(\U\) = 100 report "\U\" severity failure;
    assert dist'pos(3 \u\) = 30 report "3 \u\" severity failure;
    assert dist'pos(x) = 200 report "x" severity failure;
    assert dist'image(x) = "200 u" report "image " & dist'image(x) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
