-- fsim: top=bf_vhdl_implicit_condition_declared_operator(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A condition that is not BOOLEAN is converted by the condition operator
-- ?? visible where it is written (IEEE 1076-2008 9.2.9), a declared one
-- included: if, elsif, while, exit/next when, assert and wait until
-- conditions of an enumeration type call the ?? of the architecture, of
-- a generate body or of the process.
entity bf_vhdl_implicit_condition_declared_operator is end;
architecture sim of bf_vhdl_implicit_condition_declared_operator is
  type t is (ta, tb);
  function "??"(x : t) return boolean is begin return x = ta; end;
  signal sv : t := tb;
begin
  process
    variable n : integer := 0;
    variable v : t := tb;
  begin
    if ta then n := n + 1; end if;
    if tb then n := n + 10; elsif ta then n := n + 100; end if;
    while v loop n := n + 1000; exit; end loop;
    v := ta;
    for i in 1 to 3 loop
      next when v;
      n := n + 10000;
    end loop;
    assert ta report "assert ta fired" severity failure;
    sv <= ta after 1 ns;
    wait until sv;
    assert n = 101 report "arch n=" & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
  gg : for g in 2 to 5 generate
    function "??"(x : t) return boolean is begin return g < 4; end;
  begin
    process
      function "??"(x : t) return boolean is begin return g > 3; end;
      variable n : integer := 0;
    begin
      if ta then n := 1; end if;
      while tb loop n := n + 10; exit; end loop;
      assert (g > 3 and n = 11) or (g <= 3 and n = 0)
        report "g=" & integer'image(g) & " n=" & integer'image(n) severity failure;
      wait;
    end process;
    process
      variable n : integer := 0;
    begin
      if tb then n := 1; end if;
      assert (g < 4 and n = 1) or (g >= 4 and n = 0)
        report "outer g=" & integer'image(g) & " n=" & integer'image(n) severity failure;
      wait;
    end process;
  end generate;
end;
