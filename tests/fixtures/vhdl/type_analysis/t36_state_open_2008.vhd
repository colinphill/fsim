-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.3 (p. 265-267) has no FILE_OPEN_STATE; STATE_OPEN is not declared before IEEE 1076-2019 16.3 (p. 303).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t36 is
end entity;
architecture a of t36 is
  constant a : boolean := state_open = state_open;
begin
end architecture;
