-- fsim: top=vhdl_block_generic_map_actual_fold_20261127(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.2, 6.5.6.2, 11.8: a block statement's formal generic
-- has the value of the actual its generic map associates, not its default;
-- the conditions of the if-generates inside the block (globally static,
-- evaluated at elaboration) and run-time reads both see that actual, for a
-- scalar generic (g => 5, default 10), an element of a constrained array
-- generic (i => (5, 6, 7), default (10, 10, 10)) and a generic left to its
-- default (k := 3, unassociated). Nested block: its actual names the outer
-- block's generic (h => g + 1).
-- Verified on Vivado xsim 2025.2.1 (gs, ga, gk, nested gh elaborated; PASS).
entity vhdl_block_generic_map_actual_fold_20261127 is
end entity;

architecture sim of vhdl_block_generic_map_actual_fold_20261127 is
  type c_a is array (integer range <>) of integer;
  signal c0, c1, c2, c3, c4, c5, c6 : natural := 0;
begin
  bl : block
    generic (g : integer := 10; i : c_a(1 to 3) := (10, 10, 10);
             k : integer := 3);
    generic map (g => 5, i => (5, 6, 7));
  begin
    gs : if g = 5 generate
      c0 <= 1;
    end generate;
    gn : if g /= 5 generate
      c1 <= 1;
    end generate;
    ga : if i(2) = 6 generate
      c2 <= 1;
    end generate;
    gb : if i(2) /= 6 generate
      c3 <= 1;
    end generate;
    gk : if k = 3 generate
      c4 <= 1;
    end generate;
    inner : block
      generic (h : integer := 0);
      generic map (h => g + 1);
    begin
      gh : if h = 6 generate
        c5 <= 1;
      end generate;
      gw : if h /= 6 generate
        c6 <= 1;
      end generate;
    end block;
    check : process
    begin
      wait for 1 ns;
      assert g = 5 and i(1) = 5 and i(2) = 6 and i(3) = 7 and k = 3
        report "FAIL: run-time generic values g=" & integer'image(g)
          & " i(1)=" & integer'image(i(1)) & " i(2)=" & integer'image(i(2))
          & " i(3)=" & integer'image(i(3)) & " k=" & integer'image(k)
        severity failure;
      assert c0 = 1 and c1 = 0 and c2 = 1 and c3 = 0 and c4 = 1
             and c5 = 1 and c6 = 0
        report "FAIL: generate selection " & integer'image(c0)
          & integer'image(c1) & integer'image(c2) & integer'image(c3)
          & integer'image(c4) & integer'image(c5) & integer'image(c6)
        severity failure;
      report "PASS";
      wait;
    end process;
  end block;
end architecture;
