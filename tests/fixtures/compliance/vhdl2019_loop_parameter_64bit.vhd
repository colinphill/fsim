-- fsim: top=vhdl2019_loop_parameter_64bit(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 5.2.3.1, 10.10: INTEGER is 64-bit in VHDL-2019, and a loop
-- parameter takes the type of its discrete range: a range beyond 32 bits
-- iterates over its own values (it was truncated to 32 bits).
entity vhdl2019_loop_parameter_64bit is
end entity;

architecture sim of vhdl2019_loop_parameter_64bit is
begin
  check : process
    variable count : natural := 0;
  begin
    for i in 2**40 to 2**40 + 1 loop
      assert i = 2**40 + count
        report "loop parameter value " & integer'image(i) & " was truncated"
        severity failure;
      count := count + 1;
    end loop;
    assert count = 2 report "the loop iterated " & integer'image(count) & " times"
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
