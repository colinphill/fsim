-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.3 (p. 265-267) has no FILE_ORIGIN_KIND or FILE_ORIGIN_BEGIN (added by IEEE 1076-2019 16.3, p. 303).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t38 is
end entity;
architecture a of t38 is
  constant a : boolean := file_origin_begin = file_origin_begin;
begin
end architecture;
