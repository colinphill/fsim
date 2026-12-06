-- fsim: top=bf_uvvm_cond_var_no_else(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.6.3: conditional_expressions ::= expression when condition
-- { else expression when condition } [ else expression ]; the final else is
-- optional and the equivalent if statement then has no else part, so the
-- target keeps its value when no condition holds (1076-2019 9.1: implicitly
-- completed by `unaffected`, a null statement, 10.6.2.1). UVVM 2026.10.27
-- (protected_types_pkg, methods_pkg, func_cov_pkg) uses this form; fsim
-- required the else (FSIM-VHDL-PARSE-115). The target is evaluated only by
-- an alternative that assigns it: with no condition true, an out-of-range
-- index raises no error and an impure index function is not called.
-- nvc 1.23.1 passes. Vivado xsim 2025.2.1 deviates: it rejects `a(far) := 5
-- when never;` at static elaboration (VRFC 10-923, index 10 out of range)
-- although no condition holds and the assignment never executes (the index
-- check is a run-time check of the executed assignment); without that line
-- xsim passes.
entity bf_uvvm_cond_var_no_else is
end entity;

architecture t of bf_uvvm_cond_var_no_else is
begin
  process
    variable v : integer := 5;
    variable r : real := 150.0;
    variable a : integer_vector(0 to 3) := (others => 0);
    variable s : integer := 0;
    variable far : integer := 10;
    variable never : boolean := false;
    variable calls : integer := 0;
    impure function next_index return integer is
    begin
      calls := calls + 1;
      return 2;
    end function;
  begin
    v := 7 when v > 10;
    assert v = 5 report "FAIL: false condition assigned" severity failure;
    v := 7 when v < 10;
    assert v = 7 report "FAIL: true condition not assigned" severity failure;
    r := 100.0 when r > 100.0;
    assert r = 100.0 report "FAIL: real cap" severity failure;
    for i in a'range loop
      a(i) := i * 10 when i mod 2 = 1;
    end loop;
    assert a = (0, 10, 0, 30) report "FAIL: indexed target" severity failure;
    for i in 0 to 3 loop
      s := 1 when i = 1 else
           2 when i = 2;
      if i = 0 then
        assert s = 0 report "FAIL: chain no condition (0)" severity failure;
      elsif i = 1 then
        assert s = 1 report "FAIL: chain first" severity failure;
      else
        assert s = 2 report "FAIL: chain second / kept" severity failure;
      end if;
    end loop;
    a(far) := 5 when never;
    a(next_index) := 7 when never;
    assert calls = 0 report "FAIL: target evaluated without assignment" severity failure;
    a(next_index) := 7 when not never;
    assert calls = 1 and a(2) = 7 report "FAIL: assigning alternative" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
