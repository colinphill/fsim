-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 once lines=10-13
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=14-16
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 only lines=17-21
-- SPDX-License-Identifier: Apache-2.0
-- Guard of run_analysis_error.cmake's several cases (test corpus
-- consolidation, 2026-12-20): case 1's one error lies in its lines and
-- passes; case 2's lines hold no error; case 3's lines hold two errors where
-- only one is allowed; the unit after them reports an error outside every
-- case. The run must fail naming cases 2 and 3 and the outside report.
entity ga is end entity;
architecture t of ga is
  signal s : integer := 1.5;
begin end architecture;
entity gb is end entity;
architecture t of gb is
begin end architecture;
entity gc is end entity;
architecture t of gc is
  signal s : integer := 2.5;
  signal u : bit := 3;
begin end architecture;
entity gd is end entity;
architecture t of gd is
  signal s : bit := 4;
begin end architecture;
