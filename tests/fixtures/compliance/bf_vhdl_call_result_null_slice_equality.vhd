-- fsim: top=bf_vhdl_call_result_null_slice_equality(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A null slice, of a function's result with bounds only run time gives,
-- equals another null array and no non-null one (9.2.3).
entity bf_vhdl_call_result_null_slice_equality is end;
architecture sim of bf_vhdl_call_result_null_slice_equality is
  type iv is array (natural range <>) of integer;
  constant c : iv(1 to 8) := (1, 2, 3, 4, 1, 2, 3, 0);
  function id(s : iv) return iv is begin return s; end;
begin
  process
    variable v : iv(1 to 8) := (1, 2, 3, 4, 1, 2, 3, 0);
    variable k : integer := 1; variable m : integer := 3;
  begin
    assert id(v)(m to k) = c(3 to 2) report "null = null" severity failure;
    assert not (id(v)(m to k) /= c(3 to 2)) report "null /= null" severity failure;
    assert id(v)(k to m) /= c(3 to 2) report "non-null /= null" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
