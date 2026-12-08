-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.4 a): in entity NS the name NS denotes the entity,
-- which hides STD.STANDARD's unit NS of TIME, so NS is no TIME value. nvc
-- 1.23.1 and Vivado xsim 2025.2.1 refuse it.
entity ns is
end entity;

architecture a of ns is
  constant c : time := ns;
begin
end architecture;
