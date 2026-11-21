-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 16.3 (p. 288) declares RANGE_DIRECTION only; DIRECTION is not a STANDARD type in any edition.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2019
entity t43 is
end entity;
architecture a of t43 is
  constant a : direction := ascending;
begin
end architecture;
