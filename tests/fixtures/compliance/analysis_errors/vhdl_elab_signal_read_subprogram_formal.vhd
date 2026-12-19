-- fsim-expect: FSIM-VHDL-ELAB-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.1 NOTE 1, 14.4.2.1: elaborating a subprogram
-- declaration of an architecture elaborates the subtype indication of each
-- formal, so a signal of the architecture read in a formal's range is read
-- during elaboration, before any signal has a value.
entity vhdl_elab_signal_read_subprogram_formal is
end entity;

architecture a of vhdl_elab_signal_read_subprogram_formal is
  signal sg : integer := 103;
  procedure ap(o : out integer range sg to 9999) is
  begin
  end procedure;
begin
  process
    variable x : integer := -1;
  begin
    ap(x);
    report integer'image(x);
    wait;
  end process;
end architecture;
-- nvc 1.x (12-19): accepted, prints -1 (keeps the actual); Vivado xsim 2025.2.1 (12-19): accepted,
-- prints -2147483648. Both are lax against IEEE 1076-2008 14.4.1 NOTE 1; fsim follows the LRM.
