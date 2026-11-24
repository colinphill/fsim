-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.6: the signal GUARD of a guarded assignment is a block's
-- implicit GUARD or an explicitly declared signal of type BOOLEAN. The user
-- signal GUARD here is of type BIT; the implied name GUARD is no condition,
-- so the condition operator ?? (9.2.9) does not convert it.
entity k3_user_guard_not_boolean is
end entity;

architecture a of k3_user_guard_not_boolean is
  signal guard : bit := '0';
  signal d, q : integer := 0;
begin
  q <= guarded d;
end architecture;
