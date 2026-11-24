-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.6.3, 16.3: no STANDARD "+" has an INTEGER and a REAL
-- operand, so the signature of the alias matches none of the operations the
-- designator denotes.
-- Expected: FSIM-VHDL-NAME-001.
-- fsim-standard: 2008
entity t50 is
end entity;
architecture a of t50 is
  alias "+" is "+" [integer, real return real];
begin
end architecture;
