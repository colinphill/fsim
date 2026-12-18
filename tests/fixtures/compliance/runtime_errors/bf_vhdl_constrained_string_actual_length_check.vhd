-- fsim-expect-run: top=bf_vhdl_constrained_string_actual_length_check std=2008
-- fsim-expect-text: bf_vhdl_constrained_string_actual_length_check.vhd:19:5: fatal[FSIM-RUN-CHECK]: VHDL actual length does not match
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 14.6: the actual of a formal of a constrained
-- STRING subtype has that subtype's length; an actual whose length only
-- run time gives (an unconstrained formal's value) two elements long for
-- a formal three elements long is an error (KF-1217-55: the formal took
-- it with 'LENGTH 3). The call with an actual of its length runs first.
entity bf_vhdl_constrained_string_actual_length_check is
end entity;

architecture sim of bf_vhdl_constrained_string_actual_length_check is
  procedure show3(s : string(1 to 3)) is
  begin
    report "'" & s & "' " & integer'image(s'length);
  end procedure;
  procedure pass_on(s : string) is
  begin
    show3(s);
  end procedure;
begin
  process
  begin
    pass_on("xyz");
    pass_on("xy");
    report "not reached" severity failure;
    wait;
  end process;
end architecture;
