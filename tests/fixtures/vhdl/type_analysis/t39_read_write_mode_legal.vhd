-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.3 (p. 301-302): FILE_OPEN_KIND is (READ_MODE, WRITE_MODE, APPEND_MODE, READ_WRITE_MODE).
-- Expected: success.
-- fsim-standard: 2019
entity t39 is
end entity;
architecture a of t39 is
  constant a : file_open_kind := read_write_mode;
  constant b : boolean := a > append_mode;
begin
end architecture;
