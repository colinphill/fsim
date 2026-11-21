-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.3 (p. 265-267) has no RANGE_DIRECTION (added by IEEE 1076-2019 16.3, p. 288).
-- Expected: FSIM-FE-VHSTD-003 (the front end rejects the predefined RANGE_DIRECTION type before 2019).
-- fsim-standard: 2008
entity t42 is
end entity;
architecture a of t42 is
  constant a : range_direction := ascending;
begin
end architecture;
