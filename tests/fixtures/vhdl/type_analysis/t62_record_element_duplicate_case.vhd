-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.2, 5.3.3: basic identifiers differing only in case
-- are the same identifier, so the elements f and F of one record type are
-- a duplicate declaration. Vivado xsim 2025.2.1 rejects it too.
-- Expected: FSIM-VHDL-SEM-035.
-- fsim-standard: 2008
entity t62 is
end entity;
architecture rtl of t62 is
  type rec is record
    f : integer;
    F : integer;
  end record;
begin
end architecture;
