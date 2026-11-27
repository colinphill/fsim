-- fsim: top=vhdl_process_unconstrained_constant_aggregate(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.4.2.2, 5.3.2.2, 9.3.3.3: a constant of an unconstrained
-- array subtype declared in a process or subprogram takes the index range of
-- its initial value; a positional aggregate's index range starts at the left
-- bound of the index subtype (NATURAL for INTEGER_VECTOR: 0), a named one
-- has its choices'. Expected values from the LRM; not verified on another
-- simulator.
entity vhdl_process_unconstrained_constant_aggregate is
end entity;

architecture sim of vhdl_process_unconstrained_constant_aggregate is
  type iarr is array (natural range <>) of integer;
  function middle return integer is
    constant k : integer_vector := (4, 5, 6);
  begin
    return k(1);
  end function;
begin
  process
    variable n : integer := 2;
    constant a3 : integer_vector := (1, 2, 0);
    constant a4 : iarr := (7, 8);
    constant a5 : integer_vector := (2 => 5, 3 => 6);
    constant a6 : integer_vector := (1, n, 0);
    variable total : integer := 0;
  begin
    assert a3'length = 3 and a3'left = 0 and a3'right = 2 severity failure;
    assert a3(0) = 1 and a3(1) = 2 and a3(2) = 0 severity failure;
    for i in a3'range loop
      total := total + a3(i);
    end loop;
    assert total = 3 severity failure;
    assert a4'length = 2 and a4(1) = 8 severity failure;
    assert a5'left = 2 and a5(3) = 6 severity failure;
    assert a6(1) = 2 severity failure;
    assert middle = 5 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
