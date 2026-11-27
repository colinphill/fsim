-- fsim: top=vhdl_std_input_host_standard_input_20261127(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.4, 6.4.2.5: STD_INPUT is the logical name of the host
-- standard input, the file STD.TEXTIO.INPUT; a file object opened for
-- reading on it (here when its declaration is elaborated) reads the host
-- standard input, and no host file of that name is opened (opening one
-- used to stop the run: "cannot open SimIR text file 'STD_INPUT'"). The
-- reads are in a branch not taken, so the run does not wait for input.
-- Values verified on Vivado xsim 2025.2.1.
use std.textio.all;

entity vhdl_std_input_host_standard_input_20261127 is
end entity;

architecture test of vhdl_std_input_host_standard_input_20261127 is
begin
  process
    variable l : line;
    variable go : boolean := false;
    file host_input : text open read_mode is "STD_INPUT";
  begin
    if go then
      readline(input, l);
      report "read " & l.all;
      readline(host_input, l);
      report "read " & l.all;
    end if;
    report "PASS";
    wait;
  end process;
end architecture;
