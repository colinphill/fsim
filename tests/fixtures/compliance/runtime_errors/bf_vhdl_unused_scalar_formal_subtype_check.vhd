-- fsim-expect-run: top=bf_vhdl_unused_scalar_formal_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the INTEGER subtype range 0 to 2147483647 (value -1)
-- SPDX-License-Identifier: Apache-2.0
-- Each actual belongs to its formal's subtype (IEEE 1076-2008 4.2.2.2,
-- 14.6), also when the function body never reads the formal: a call whose
-- result did not depend on the actual was folded without the check.
entity bf_vhdl_unused_scalar_formal_subtype_check is
end entity;

architecture sim of bf_vhdl_unused_scalar_formal_subtype_check is
  function f(x : natural) return integer is
  begin
    return 5;
  end function;
begin
  process
    variable i : integer := -1;
  begin
    report "unexpected: " & integer'image(f(i));
    wait;
  end process;
end architecture;
