-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 once line=18 lines=16-19
-- fsim-expect-text: no interpretation of
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=20-22
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 only lines=23-27
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 line=31 lines=28-31
-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008 lines=32-35
-- fsim-expect-text: a text no report contains
-- SPDX-License-Identifier: Apache-2.0
-- Guard of run_analysis_error.cmake's several cases (test corpus
-- consolidation, 2026-12-20): case 1 (ga) reports its one error at its
-- line=, with its text, and passes; case 2 (gb) holds no error; case 3 (gc)
-- holds two errors where only one is allowed; case 4 (ge) names a line
-- where no error is reported; case 5 (gf) names a text its report does not
-- contain; the unit after them (gd) reports an error outside every case. The
-- run must fail naming cases 2 to 5 and the outside report, not case 1.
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
entity ge is end entity;
architecture t of ge is
  signal s : integer := 3.5;
begin end architecture;
entity gf is end entity;
architecture t of gf is
  signal s : integer := 4.5;
begin end architecture;
entity gd is end entity;
architecture t of gd is
  signal s : bit := 4;
begin end architecture;
