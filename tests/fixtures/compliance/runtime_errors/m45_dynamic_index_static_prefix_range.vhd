-- fsim-expect-run: top=m45_dynamic_index_static_prefix_range std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5: the index value 5 of s(3 downto 0)(i) does not
-- belong to the index range 3 downto 0 of the slice, an error when the
-- target is evaluated at run time, although 5 belongs to the range of s.
-- The statement drives s(3 downto 0) only (14.7.2), so the other process
-- may drive s(7 downto 4). Vivado xsim 2025.2.1 reports "Index 5 out of
-- bound 3 downto 0" when s has no other driver; with the driver of
-- s(7 downto 4) it skips the check and reaches the next statement, a
-- deviation from 8.4 that fsim does not follow.
entity m45_dynamic_index_static_prefix_range is
end entity m45_dynamic_index_static_prefix_range;

architecture t of m45_dynamic_index_static_prefix_range is
  signal s : bit_vector(7 downto 0);
  signal i : integer := 5;
begin
  low : process
  begin
    report "before";
    s(3 downto 0)(i) <= '1';
    report "not reached" severity failure;
    wait;
  end process;
  high : process begin s(7 downto 4) <= "1010"; wait; end process;
end architecture t;
