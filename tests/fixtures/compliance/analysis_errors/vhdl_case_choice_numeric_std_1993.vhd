-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 8.8, 7.4.1 d): a case choice is locally static, and a
-- function call is a locally static primary only when it calls an implicitly
-- defined operator; NUMERIC_STD.TO_SIGNED is not one (VHDL-2008 9.4.2 e)
-- adds the operations of NUMERIC_STD).
library ieee;
use ieee.numeric_std.all;
entity vhdl_case_choice_numeric_std_1993 is
end entity;

architecture a of vhdl_case_choice_numeric_std_1993 is
  signal sel : signed(7 downto 0);
begin
  process
  begin
    case sel is
      when to_signed(3, 8) => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;
