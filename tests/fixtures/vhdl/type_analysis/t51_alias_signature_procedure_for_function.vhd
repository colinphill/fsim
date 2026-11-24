-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3: a signature without a return type matches a
-- procedure's profile only; "+" of INTEGER is a function.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t51 is
end entity;
architecture a of t51 is
  alias "+" is "+" [integer, integer];
begin
end architecture;
