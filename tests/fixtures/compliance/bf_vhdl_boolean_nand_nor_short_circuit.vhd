-- fsim: top=bf_vhdl_boolean_nand_nor_short_circuit(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- NAND and NOR of BOOLEAN are short-circuit operations: the right operand
-- is evaluated only when the left one does not decide the result (IEEE
-- 1076-2008 9.2.2).
entity bf_vhdl_boolean_nand_nor_short_circuit is end;
architecture sim of bf_vhdl_boolean_nand_nor_short_circuit is
begin
  process
    variable calls : natural := 0;
    impure function counted(x : natural) return boolean is
    begin
      calls := calls + 1;
      return x = 3;
    end function;
    variable k : integer := -1;
    variable f : boolean := false;
    variable t : boolean := true;
    variable r : boolean;
  begin
    -- k is out of NATURAL's range: evaluating the right operand would fail.
    assert (f nand counted(k)) report "false nand" severity failure;
    assert not (t nor counted(k)) report "true nor" severity failure;
    assert calls = 0 report "right operand evaluated" severity failure;
    r := t nand counted(3);
    assert not r and calls = 1 report "true nand" severity failure;
    r := f nor counted(4);
    assert r and calls = 2 report "false nor" severity failure;
    report "PASS";
    wait;
  end process;
end;
