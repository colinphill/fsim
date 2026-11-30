-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 8.3, 15.4.3: the suffix f is a basic identifier and the
-- record's only element \f\ an extended one; they are distinct, so r.f
-- names no element of the record type. Vivado xsim 2025.2.1 rejects it too.
-- Expected: FSIM-VHDL-NAME-009.
-- fsim-standard: 2008
entity t63 is
end entity;
architecture rtl of t63 is
  type rec is record
    \f\ : integer;
  end record;
  signal r : rec;
  signal s : integer;
begin
  s <= r.f;
end architecture;
