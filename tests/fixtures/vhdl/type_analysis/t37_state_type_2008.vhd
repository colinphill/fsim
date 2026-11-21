-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.3 (p. 265-267) has no type FILE_OPEN_STATE (added by IEEE 1076-2019 16.3, p. 303).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t37 is
end entity;
architecture a of t37 is
  constant a : file_open_state := file_open_state'left;
begin
end architecture;
