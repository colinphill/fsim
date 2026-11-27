-- fsim: top=vhdl_real_generic_actual_fold_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.6.2, 9.4.3, 9.2.3, 11.8: a REAL generic has the value of
-- its actual (r => 2.5, default 1.0) wherever it is read: in a run-time
-- read (r = 2.5), in a constant initializer folded at elaboration (n := INTEGER(r * 2.0) = 5,
-- half := r / 2.0 = 1.25), and in the REAL relations of if-generate
-- conditions (globally static): r > 2.0, r = 2.5 and half <= 1.0, and in a
-- loop-generate bound (1 to INTEGER(r * 2.0): 5 iterations).
-- Verified on Vivado xsim 2025.2.1 (g1, g3, g5 elaborated; PASS).
entity vrgaf_cell is
  generic (r : real := 1.0);
  port (count : out natural);
end entity;

architecture a of vrgaf_cell is
  constant n : integer := integer(r * 2.0);
  constant half : real := r / 2.0;
  signal c1, c2, c3, c4, c5 : natural := 0;
  type hit_array is array (1 to 8) of natural;
  signal hits : hit_array := (others => 0);
begin
  gl : for i in 1 to integer(r * 2.0) generate
    hits(i) <= 1;
  end generate;
  g1 : if r > 2.0 generate
    c1 <= 1;
  end generate;
  g2 : if half <= 1.0 generate
    c2 <= 10;
  end generate;
  g3 : if r = 2.5 generate
    c3 <= 100;
  end generate;
  g4 : if n /= 5 generate
    c4 <= 1000;
  end generate;
  g5 : if n = 5 generate
    c5 <= 10000;
  end generate;
  count <= c1 + c2 + c3 + c4 + c5;
  check : process
    variable total : natural := 0;
  begin
    wait for 0 ns;
    for k in hits'range loop
      total := total + hits(k);
    end loop;
    assert total = 5
      report "FAIL: loop-generate iterations " & integer'image(total)
      severity failure;
    assert r = 2.5 and n = 5 and half = 1.25
      report "FAIL: r=" & real'image(r) & " n=" & integer'image(n)
        & " half=" & real'image(half)
      severity failure;
    wait;
  end process;
end architecture;

entity vhdl_real_generic_actual_fold_20261127 is
end entity;

architecture sim of vhdl_real_generic_actual_fold_20261127 is
  signal count : natural;
begin
  u : entity work.vrgaf_cell
    generic map (r => 2.5)
    port map (count => count);

  check : process
  begin
    wait for 1 ns;
    assert count = 10101
      report "FAIL: count = " & integer'image(count) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
