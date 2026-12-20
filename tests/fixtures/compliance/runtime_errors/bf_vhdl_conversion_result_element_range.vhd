-- fsim-expect-run: top=bf_vhdl_conversion_result_element_range std=2008
-- fsim-expect-text: -1
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: each element of an array conversion's result belongs to the target's element subtype, for an
-- operand whose length only run time gives too.
entity bf_vhdl_conversion_result_element_range is
end entity;

architecture sim of bf_vhdl_conversion_result_element_range is
  type integers is array (natural range <>) of integer;
  type naturals is array (natural range <>) of natural;

  function make(n : natural; last : integer) return integers is
    variable r : integers(1 to n) := (others => 1);
  begin
    r(n) := last;
    return r;
  end function;

  function total(v : naturals) return integer is
    variable t : integer := 0;
  begin
    for i in v'range loop
      t := t + v(i);
    end loop;
    return t;
  end function;
begin
  process
    variable n : natural := 20;
  begin
    assert total(naturals(make(n, 4))) = 23 severity failure;
    report integer'image(total(naturals(make(n, -1))));
    wait;
  end process;
end architecture;
