-- fsim-expect-run: top=m45_run_check_index_range std=2008
-- fsim-expect-text: m45_run_check_index_range.vhd:24:5: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix; process 'm45_run_check_index_range.p'
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4: the index value 5 does not belong to the index range
-- 3 downto 0 of v, an error when the name is evaluated. F-K-V174: an index
-- check is named as one (it was "VHDL integer subtype range check failed").
-- The index comes from a signal, so no tool folds it. Vivado xsim 2025.2.1
-- (xelab --rangecheck): reaches PASS without a
-- report (with a static index it reports "index 5 is out of array
-- constraint 3 downto 0" at elaboration), a deviation from 8.4 that fsim
-- does not follow.
entity m45_run_check_index_range is
end entity;
architecture a of m45_run_check_index_range is
  signal five : integer := 0;
begin
  five <= 5 after 1 ns;
  p : process
    variable v : bit_vector(3 downto 0);
    variable k : integer;
  begin
    wait for 2 ns;
    k := five;
    v(k) := '1';
    report "PASS";
    wait;
  end process;
end architecture;
