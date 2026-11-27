-- fsim-expect: FSIM-VHDL-SEM-131 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.7: "For a package declaration that appears in a
-- subprogram body, a process statement, or a protected type body, ... it is
-- an error if a signal declaration, a disconnection specification, or a PSL
-- declaration appears as a package declarative item of such a package
-- declaration."
entity vhdl_local_package_process_signal is
end entity;

architecture a of vhdl_local_package_process_signal is
begin
  process
    package proc_pkg is
      signal s : bit;
    end package;
  begin
    wait;
  end process;
end architecture;
