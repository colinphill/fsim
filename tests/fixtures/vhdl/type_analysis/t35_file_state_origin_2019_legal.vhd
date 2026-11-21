-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.3 (p. 303): FILE_OPEN_STATE is (STATE_OPEN, STATE_CLOSED) and FILE_ORIGIN_KIND is (FILE_ORIGIN_BEGIN, FILE_ORIGIN_CURRENT, FILE_ORIGIN_END).
-- Expected: success.
-- fsim-standard: 2019
entity t35 is
end entity;
architecture a of t35 is
  constant a : file_open_state := state_open;
  constant b : file_open_state := state_closed;
  constant c : boolean := a < b;
  constant d : file_origin_kind := file_origin_current;
  constant e : boolean := d = file_origin_end and file_origin_begin < d;
  constant f : file_open_state := file_open_state'right;
begin
end architecture;
