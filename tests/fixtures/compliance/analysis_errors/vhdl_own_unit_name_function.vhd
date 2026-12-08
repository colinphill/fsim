-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 12.3, 12.4 a): in entity NOW the name NOW denotes the
-- entity; STD.STANDARD's function NOW is a homograph of it (overloading is
-- allowed for at most one of the two) and is not made directly visible, so
-- no interpretation of NOW is a TIME value. nvc 1.23.1 and Vivado xsim
-- 2025.2.1 refuse it.
entity now is
end entity;

architecture a of now is
begin
  process
  begin
    report time'image(now);
    wait;
  end process;
end architecture;
