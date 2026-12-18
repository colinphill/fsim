-- fsim: top=bf_vhdl_alias_static_names(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2 c), 8.1, 9.4: static names an object alias may
-- alias. Each index is a static expression: a generic (9.4.3 c)), an
-- attribute of a signal of static subtype (9.4.3 k)), a constant of a
-- process (9.4.3 e), whatever its value), a call of a pure function with
-- static actuals (9.4.3 i)), a literal; in a subprogram, a constant of it
-- that is locally static (9.4.2 e)), a selected element of a formal (8.3).
-- nvc 1.16 and Vivado xsim 2025.2.1 accept each.
entity bf_vhdl_alias_static_names is
  generic (g : integer := 2);
end entity;

architecture sim of bf_vhdl_alias_static_names is
  signal s : bit_vector(1 to 4) := "0110";
  type rec is record
    f : integer;
  end record;
  pure function pf(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p(constant v : in string; constant r : in rec) is
    constant lk : integer := 2;
    alias e1 : character is v(1);
    alias e2 : character is v(lk);
    alias e3 : character is v(pf(3));
    alias ef : integer is r.f;
  begin
    assert e1 = 'a' and e2 = 'b' and e3 = 'c' and ef = 7 severity failure;
  end procedure;
  alias sg : bit is s(g);
  alias sl : bit is s(s'left);
begin
  process
    constant pc : integer := pf(3);
    alias sp : bit is s(pc);
    alias sf : bit is s(pf(4));
  begin
    p("abcd", (f => 7));
    assert sg = '1' and sl = '0' and sp = '1' and sf = '0' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
