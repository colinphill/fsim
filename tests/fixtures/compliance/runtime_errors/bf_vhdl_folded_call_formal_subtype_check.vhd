-- fsim-expect-run: top=bf_vhdl_folded_call_formal_subtype_check std=2008
-- fsim-expect-text: outside of the INTEGER subtype range 0 to 2147483647
-- SPDX-License-Identifier: Apache-2.0
--
-- An actual that does not belong to its formal's subtype is an error
-- (IEEE 1076-2008 4.2.2.2, 14.6), also when the call's actual is a
-- constant and the function's value could be computed during elaboration:
-- `fn(cm1)` with fn(x : NATURAL) is not fn's body's value -1 + 1.
entity bf_vhdl_folded_call_formal_subtype_check is
end entity;

architecture sim of bf_vhdl_folded_call_formal_subtype_check is
  constant cm1 : integer := -1;

  function fn(x : natural) return integer is
  begin
    return x + 1;
  end function;
begin
  process
  begin
    report "fn(cm1) = " & integer'image(fn(cm1));
    report "FAIL: no subtype error" severity failure;
    wait;
  end process;
end architecture;
