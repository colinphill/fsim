-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.5.2, 5.8.5, 10.5.2.1: the port A written with an
-- unspecified type indication has an anonymous type of its own, so it
-- cannot be the value assigned to the INTEGER port R (12.5).
-- Vivado xsim 2025.2.1 rejects it at analysis (VRFC 10-1471).
-- Expected: FSIM-VHDL-TYPE-001.
-- fsim-standard: 2019
entity t58 is
  port (
    a : in type is range <>;
    r : out integer);
end entity;
architecture rtl of t58 is
begin
  r <= a;
end architecture;
