-- fsim-expect: FSIM-FE-VHSTD-003 std=2008 lines=7-15
-- fsim-expect: FSIM-VHDL-SEM-035 std=2008 lines=18-31
-- SPDX-License-Identifier: Apache-2.0
-- Topic file: 2 analysis error cases, each checked on the reports within its lines= (run_analysis_error.cmake).

-- ==== t42_range_direction_2008 ====
-- IEEE 1076-2008 16.3 (p. 265-267) has no RANGE_DIRECTION (added by IEEE 1076-2019 16.3, p. 288).
-- Expected: FSIM-FE-VHSTD-003 (the front end rejects the predefined RANGE_DIRECTION type before 2019).
-- fsim-standard: 2008
entity t42 is
end entity;
architecture a of t42 is
  constant a : range_direction := ascending;
begin
end architecture;

-- ==== t62_record_element_duplicate_case ====
-- IEEE 1076-2019 15.4.2, 5.3.3: basic identifiers differing only in case
-- are the same identifier, so the elements f and F of one record type are
-- a duplicate declaration. Vivado xsim 2025.2.1 rejects it too.
-- Expected: FSIM-VHDL-SEM-035.
-- fsim-standard: 2008
entity t62 is
end entity;
architecture rtl of t62 is
  type rec is record
    f : integer;
    F : integer;
  end record;
begin
end architecture;
