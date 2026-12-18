-- fsim: top=bf_vhdl_thread_procedure_waits(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.2, 4.2.2.3: a procedure called from a process may wait;
-- its signal parameter of mode inout is read and driven across the waits
-- (the driver is the process's), so each call adds its terms one
-- nanosecond apart.
entity bf_vhdl_thread_procedure_waits is
end entity;

architecture a of bf_vhdl_thread_procedure_waits is
  signal s : integer := 0;
  procedure step(signal x : inout integer; n : integer) is
  begin
    for i in 1 to n loop
      x <= x + i;
      wait for 1 ns;
    end loop;
  end procedure;
begin
  process
  begin
    for k in 1 to 50 loop
      step(s, 4);
    end loop;
    assert s = 500 severity failure;
    assert now = 200 ns severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
