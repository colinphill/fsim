-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.3 (p. 288): type RANGE_DIRECTION is (ASCENDING, DESCENDING); the 2019 STANDARD names no type DIRECTION.
-- Expected: success.
-- fsim-standard: 2019
entity t41 is
end entity;
architecture a of t41 is
  constant a : range_direction := ascending;
  constant b : boolean := a /= descending;
begin
end architecture;
