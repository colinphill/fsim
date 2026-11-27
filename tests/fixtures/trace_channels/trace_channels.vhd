-- fsim: top=trace_channels(t) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- The design of the trace-channel test (tests/cmake/RunTraceChannelsCase.cmake,
-- docs/trace-channels.md). The child's formal generic function TWICE is left
-- to its box default (IEEE 1076-2019 6.5.6.2): of the two TWICE visible at
-- the instance, the one whose profile conforms (INTEGER) is its actual. MAKE
-- is overloaded on its result type alone, so each call has two
-- interpretations and its context chooses one (12.5).
entity trace_channels_child is
  generic (function twice (x : integer) return integer is <>);
  port (o : out integer);
end entity;

architecture a of trace_channels_child is
begin
  o <= twice(21);
end architecture;

entity trace_channels is
end entity;

architecture t of trace_channels is
  function twice (x : integer) return integer is
  begin
    return 2 * x;
  end function;
  function twice (x : boolean) return boolean is
  begin
    return not x;
  end function;
  function make return integer is
  begin
    return 7;
  end function;
  function make return boolean is
  begin
    return true;
  end function;
  signal s : integer;
begin
  child : entity work.trace_channels_child(a) port map (o => s);

  process
    variable v : integer;
    variable b : boolean;
  begin
    wait for 1 ns;
    v := make;
    b := make;
    assert s = 42 report "child: " & integer'image(s) severity failure;
    assert v = 7 and b report "make" severity failure;
    if s = 42 and v = 7 and b then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
