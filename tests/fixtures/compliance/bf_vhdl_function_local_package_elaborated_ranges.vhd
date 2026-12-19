-- fsim: top=bf_vhdl_function_local_package_elaborated_ranges(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A package declared in a function is elaborated with each call's
-- declarative part (IEEE 1076-2008 4.7, 14.4.2): a range of its subtypes,
-- record element subtypes and procedure formals that names the function's
-- formal is that call's, and gives the implicit initial value of objects of
-- the subtype (6.4.2.3) and of an unassigned out formal (14.6 b) 5)).
entity bf_vhdl_function_local_package_elaborated_ranges is
end entity;

architecture sim of bf_vhdl_function_local_package_elaborated_ranges is
  function f(n : integer) return string is
    variable w : integer := -1;
    package lp is
      subtype st is integer range n + 1 to 100;
      constant c : integer := n * 3;
      type rt is record
        e : integer range n + 2 to 100;
      end record;
      procedure pq(o : out integer range n + 4 to 100);
    end package;
    package body lp is
      procedure pq(o : out integer range n + 4 to 100) is
      begin
      end procedure;
    end package body;
    variable s : lp.st;
    variable r : lp.rt;
  begin
    lp.pq(w);
    return integer'image(s) & " " & integer'image(r.e) & " " & integer'image(w)
      & " " & integer'image(lp.c);
  end function;
begin
  process
  begin
    assert f(10) = "11 12 14 30" report "f(10) = " & f(10) severity failure;
    assert f(-10) = "-9 -8 -6 -30" report "f(-10) = " & f(-10) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19) does not parse a package declared in a subprogram; Vivado xsim 2025.2.1
-- (12-19): "Package Declaration inside Procedure or Function is not supported yet for
-- simulation". The expected values follow IEEE 1076-2008 14.4.2 and 14.6.
