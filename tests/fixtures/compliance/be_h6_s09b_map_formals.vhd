-- fsim: top=s09b_map_formals(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 15.4.3, 6.5.7.2, 6.5.7.3: an extended identifier is one identifier
-- (it may contain '.', its case matters, it is distinct from every basic
-- identifier): named port- and generic-map formals, extended (whole and individual). Gate BE H6 LRM-risk probe s09b_map_formals. Vivado xsim 2025.2.1 passes.
entity s09b_leaf is
  generic (\G.n\ : integer := 0);
  port (\P.o\ : out integer; \R.e\ : out bit_vector(0 to 1));
end entity;
architecture a of s09b_leaf is begin \P.o\ <= \G.n\; \R.e\ <= "10"; end architecture;
entity s09b_map_formals is end entity;
architecture t of s09b_map_formals is
  signal s1 : integer := 0;
  signal b : bit_vector(0 to 1);
begin
  U : entity work.s09b_leaf generic map (\G.n\ => 3) port map (\P.o\ => s1, \R.e\(0) => b(1), \R.e\(1) => b(0));
  process begin
    wait for 1 ns;
    if s1 = 3 and b = "01" then report "PASS"; else report "FAIL" & integer'image(s1); end if;
    wait;
  end process;
end architecture;
