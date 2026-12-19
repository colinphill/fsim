-- fsim: top=bf_vhdl_out_formal_captured_range_initial_value(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An out variable formal the procedure does not assign copies back its
-- subtype's leftmost value (IEEE 1076-2008 14.6 b) 5), 6.4.2.3, 4.2.2.1),
-- also when that subtype's range is known only when the procedure's
-- declaration is elaborated (14.4.2): a named subtype of the enclosing
-- function, an anonymous range of the formal, and 'RANGE/'REVERSE_RANGE of
-- the enclosing function's array formal.
entity bf_vhdl_out_formal_captured_range_initial_value is
end entity;

architecture sim of bf_vhdl_out_formal_captured_range_initial_value is
  type iv is array (natural range <>) of integer;

  function named(a, b : integer) return integer is
    subtype loc is integer range a to b;
    variable v : loc := b;
    variable w : integer range b downto a := a;
    procedure q(n : integer; o : out loc; z : out integer range b downto a) is
    begin
      if n = 1 then o := b; z := a; end if;
    end procedure;
  begin
    q(1, v, w);
    assert v = b and w = a report "assigned out formals" severity failure;
    v := b; w := a;
    q(0, v, w);
    return v * 1000 + w;
  end function;

  function ranged(v : iv) return integer is
    variable x : integer range v'range := v'right;
    variable z : integer range v'reverse_range := v'right;
    procedure q(n : integer; o : out integer range v'range; p : out integer range v'reverse_range) is
    begin
      if n = 1 then o := v'right; p := v'left; end if;
    end procedure;
  begin
    q(0, x, z);
    return x * 1000 + z;
  end function;
begin
  process
    variable a : iv(4 to 7);
    variable b : iv(12 downto 10);
    variable r : integer;
  begin
    wait for 1 ns;
    r := named(3, 8);
    assert r = 3008 report "named(3, 8) = " & integer'image(r) severity failure;
    r := named(-7, -2);
    assert r = -7000 + (-2) report "named(-7, -2) = " & integer'image(r) severity failure;
    r := ranged(a);
    assert r = 4007 report "ranged(4 to 7) = " & integer'image(r) severity failure;
    r := ranged(b);
    assert r = 12010 report "ranged(12 downto 10) = " & integer'image(r) severity failure;
    report "PASS";
    wait;
  end process;

  -- A process variable read when the process's declarations are
  -- elaborated (a signal there would be FSIM-VHDL-ELAB-001, 14.4.1).
  variable_bound : process
    variable top_bound : integer := 9;
    variable o : integer := 0;
    procedure q(n : integer; f : out integer range top_bound downto 1) is
    begin
      if n = 1 then f := 1; end if;
    end procedure;
  begin
    q(0, o);
    assert o = 9 report "variable-bound out formal = " & integer'image(o) severity failure;
    wait;
  end process;
end architecture;
