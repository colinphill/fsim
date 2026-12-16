-- fsim: top=bf_vhdl_one_value_actual(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.2.2.1, 4.2.2.2: a value of an enumeration type with one
-- literal (UVVM's t_void, used for dummy parameters) passed to a procedure
-- in a process that waits on a clock: the formal holds the one literal,
-- and the process around the calls keeps its own values (the kernel
-- compiles such a process: the actual carries no bits).
entity bf_vhdl_one_value_actual is
end entity;

architecture sim of bf_vhdl_one_value_actual is
  type t_void is (VOID);
  signal clk : bit := '0';
  signal done : boolean := false;

  procedure await_start(constant dummy : in t_void; variable seen : inout natural) is
  begin
    if dummy = VOID and t_void'pos(dummy) = 0 and dummy = t_void'left then
      seen := seen + 1;
    end if;
  end procedure;

  function count_void(constant dummy : t_void; base : integer) return integer is
  begin
    if dummy = VOID then
      return base + 1;
    end if;
    return base - 1000;
  end function;
begin
  clk <= not clk after 5 ns when not done;

  process
    variable seen : natural := 0;
    variable total : integer := 0;
    variable cycles : natural := 0;
  begin
    for i in 1 to 40 loop
      await_start(VOID, seen);
      total := count_void(VOID, total);
      wait until clk = '1';
      cycles := cycles + 1;
    end loop;
    if seen = 40 and total = 40 and cycles = 40 then
      report "PASS";
    else
      report "FAIL seen=" & integer'image(seen) & " total=" & integer'image(total)
        & " cycles=" & integer'image(cycles);
    end if;
    done <= true;
    wait;
  end process;
end architecture;
