-- fsim: top=s01c_static_eval(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 9.4: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): static evaluation through extended constants and record elements. Gate BE H6 LRM-risk probe s01c_static_eval. Vivado xsim 2025.2.1 passes.
package \Pk.s\ is
  constant n : integer := 3;
  constant \N.e\ : integer := 2;
  type r is record \E.f\ : integer; g : integer; end record;
  constant \R.c\ : r := (\E.f\ => 1, g => 5);
end package;
entity s01_leaf is generic (g : integer := 0); port (o : out integer); end entity;
architecture a of s01_leaf is begin o <= g; end architecture;
entity s01c_static_eval is end entity;
architecture t of s01c_static_eval is
  constant \K.n\ : integer := 4;
  signal v : bit_vector(0 to \K.n\);
  signal w : bit_vector(0 to work.\Pk.s\.n);
  signal u : bit_vector(1 to work.\Pk.s\.\N.e\);
  subtype st is integer range 0 to work.\Pk.s\.\R.c\.g;
  signal o1, o2 : integer := 0;
begin
  G1 : for i in 0 to work.\Pk.s\.n generate
    constant m : integer := i;
  begin
  end generate;
  G2 : if work.\Pk.s\.\R.c\.\E.f\ = 1 generate
    U1 : entity work.s01_leaf generic map (g => work.\Pk.s\.\N.e\ + work.\Pk.s\.\R.c\.g) port map (o => o1);
  end generate;
  U2 : entity work.s01_leaf generic map (g => \K.n\) port map (o => o2);
  process begin
    wait for 1 ns;
    if v'length = 5 and w'length = 4 and u'length = 2 and st'high = 5 and o1 = 7 and o2 = 4 then
      report "PASS";
    else
      report "FAIL " & integer'image(v'length) & integer'image(w'length) & integer'image(u'length) & integer'image(st'high) & integer'image(o1) & integer'image(o2);
    end if;
    wait;
  end process;
end architecture;
