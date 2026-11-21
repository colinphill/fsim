-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.3 (p. 267): FILE_OPEN_KIND has only READ_MODE, WRITE_MODE, APPEND_MODE; READ_WRITE_MODE is added by IEEE 1076-2019 16.3 (p. 302).
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t40 is
end entity;
architecture a of t40 is
  constant a : file_open_kind := read_write_mode;
begin
end architecture;
