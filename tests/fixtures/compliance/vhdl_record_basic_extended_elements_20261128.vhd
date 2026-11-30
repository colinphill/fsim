-- fsim: top=vhdl_record_basic_extended_elements_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 15.4.3: an extended identifier is distinct from every
-- basic identifier, so the record elements f and \F\ are two elements
-- (5.3.3) and a suffix or element-name choice selects the element whose
-- identifier it writes (8.3, 9.3.3.2): r.f selects f, r.\F\ selects \F\.
-- The selections are read as port actuals and formals' targets, signal
-- and variable reads and writes, aggregate choices, a member of a function
-- result, a record constraint naming each element (5.3.3) and 'LENGTH of
-- each constrained element. Vivado xsim 2025.2.1 passes every check.
entity vhdl_record_basic_extended_elements_sub is
  port (a : in integer; b : out integer);
end entity;
architecture rtl of vhdl_record_basic_extended_elements_sub is
begin
  b <= a + 1;
end architecture;

entity vhdl_record_basic_extended_elements_20261128 is
end entity;

architecture sim of vhdl_record_basic_extended_elements_20261128 is
  type rec is record
    f : integer;
    \F\ : integer;
    g : integer;
  end record;
  type vec is array (natural range <>) of bit;
  type vrec is record
    f : vec;
    \F\ : vec;
  end record;
  subtype vrec_c is vrec(f(0 to 1), \F\(0 to 4));
  function make (x : integer) return rec is
  begin
    return (f => x, \F\ => 10 * x, g => 0);
  end function;
  signal r : rec := (f => 1, \F\ => 7, g => 2);
  signal o : rec;
begin
  u1 : entity work.vhdl_record_basic_extended_elements_sub
    port map (a => r.f, b => o.g);
  u2 : entity work.vhdl_record_basic_extended_elements_sub
    port map (a => r.\F\, b => o.\F\);
  process
    variable v : rec;
    variable w : vrec_c;
  begin
    wait for 1 ns;
    v := r;
    v.g := r.f + r.\F\;
    assert o.g = 2 report "FAIL: o.g" severity failure;
    assert o.\F\ = 8 report "FAIL: o.\F\" severity failure;
    assert v.g = 8 report "FAIL: v.g" severity failure;
    assert v.f = 1 and v.\F\ = 7 report "FAIL: v copy" severity failure;
    v.\F\ := 30;
    assert v.f = 1 and v.\F\ = 30 report "FAIL: v.\F\ write" severity failure;
    v := (\F\ => 5, others => 0);
    assert v.f = 0 and v.\F\ = 5 and v.g = 0 report "FAIL: choice \F\" severity failure;
    v := (f => 4, \F\ => 6, g => 9);
    assert v.f = 4 and v.\F\ = 6 and v.g = 9 report "FAIL: choices" severity failure;
    assert make(3).f = 3 report "FAIL: make(3).f" severity failure;
    assert make(3).\F\ = 30 report "FAIL: make(3).\F\" severity failure;
    assert w.f'length = 2 report "FAIL: w.f'length" severity failure;
    assert w.\F\'length = 5 report "FAIL: w.\F\'length" severity failure;
    report "o.g=" & integer'image(o.g) & " o.F=" & integer'image(o.\F\)
      & " v.g=" & integer'image(v.g);
    report "PASS";
    wait;
  end process;
end architecture;
