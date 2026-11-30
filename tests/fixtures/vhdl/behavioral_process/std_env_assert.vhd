-- SPDX-License-Identifier: Apache-2.0
--
-- The STD.ENV assertion controls and queries (IEEE 1076-2019 16.5.6) in a
-- VHDL behavioral process, compiled in the kernel's thread
-- (KOp::vhdl_assert): counts per severity level and in total,
-- IsVhdlAssertFailed, ClearVhdlAssert, enabling and disabling a level (a
-- disabled report is neither printed nor counted), the message format of a
-- level and its validity, and the TEXTIO read severity. Each value is
-- reported after a wait, so the thread suspends between the calls. The
-- values follow 16.5.6 and 10.9 (a report statement is an assertion
-- violation of its severity, counted as one); not verified on a commercial
-- simulator (Vivado xsim 2025.2.1 implements these subprograms as stubs:
-- every count 0, every level disabled, every format invalid).
entity std_env_assert is
end entity;

architecture test of std_env_assert is
begin
  process
    variable valid : boolean;
  begin
    report "start warnings=" & integer'image(std.env.GetVhdlAssertCount(warning))
      & " failed=" & boolean'image(std.env.IsVhdlAssertFailed);
    report "first warning" severity warning;
    wait for 1 ns;
    report "after one warning=" & integer'image(std.env.GetVhdlAssertCount(warning))
      & " total=" & integer'image(std.env.GetVhdlAssertCount)
      & " failed=" & boolean'image(std.env.IsVhdlAssertFailed(warning));
    report "first error" severity error;
    wait for 1 ns;
    report "after one error=" & integer'image(std.env.GetVhdlAssertCount(error))
      & " total=" & integer'image(std.env.GetVhdlAssertCount);
    std.env.SetVhdlAssertEnable(warning, false);
    report "hidden warning" severity warning;
    wait for 1 ns;
    report "disabled warnings=" & integer'image(std.env.GetVhdlAssertCount(warning))
      & " enabled=" & boolean'image(std.env.GetVhdlAssertEnable(warning));
    std.env.SetVhdlAssertEnable(warning, true);
    std.env.ClearVhdlAssert;
    wait for 1 ns;
    report "cleared total=" & integer'image(std.env.GetVhdlAssertCount)
      & " failed=" & boolean'image(std.env.IsVhdlAssertFailed)
      & " enabled=" & boolean'image(std.env.GetVhdlAssertEnable(warning));
    std.env.SetVhdlAssertFormat(note, "{S}|{r}", valid);
    wait for 1 ns;
    report "format valid=" & boolean'image(valid);
    std.env.SetVhdlAssertFormat(note, "{r}", valid);
    report "note format=" & std.env.GetVhdlAssertFormat(note)
      & " valid=" & boolean'image(valid);
    std.env.SetVhdlReadSeverity(failure);
    wait for 1 ns;
    report "read severity=" & severity_level'image(std.env.GetVhdlReadSeverity);
    std.env.SetVhdlReadSeverity(error);
    report "notes=" & integer'image(std.env.GetVhdlAssertCount(note));
    wait;
  end process;
end architecture;
