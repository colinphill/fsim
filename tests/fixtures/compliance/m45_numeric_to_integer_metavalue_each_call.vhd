-- fsim: top=m45_numeric_to_integer_metavalue_each_call(test) std=2019
-- SPDX-License-Identifier: Apache-2.0
--
-- NUMERIC_STD TO_INTEGER of a value holding a metavalue asserts "NUMERIC_STD.
-- TO_INTEGER: metavalue detected, returning 0" (severity WARNING) and returns
-- 0 on every call (IEEE 1076-2019 16.8.5.3, the NUMERIC_STD body): the same
-- call site run three times warns three times. Both a value of static length
-- (a signal) and one whose length is known only when the call runs (an
-- unconstrained formal of a function) warn. Counted by
-- STD.ENV.GetVhdlAssertCount (16.5.6). Vivado xsim 2025.2.1 issues none of
-- these package-body warnings (its own numeric_std); the results (0) agree.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity m45_numeric_to_integer_metavalue_each_call is
end entity;

architecture test of m45_numeric_to_integer_metavalue_each_call is
  signal u : unsigned(3 downto 0) := "10X1";
  signal s : signed(3 downto 0) := "1X01";

  function conv(v : unsigned) return integer is
  begin
    return to_integer(v);
  end function;
begin
  process
    variable before, i : natural;
    variable failures : natural := 0;
    variable result : integer;
    variable w : unsigned(5 downto 0) := "00U000";
  begin
    before := std.env.GetVhdlAssertCount(warning);
    for k in 1 to 3 loop
      result := to_integer(u);
      if result /= 0 then failures := failures + 1; end if;
    end loop;
    if std.env.GetVhdlAssertCount(warning) - before /= 3 then
      failures := failures + 1;
    end if;
    before := std.env.GetVhdlAssertCount(warning);
    result := to_integer(s);
    if result /= 0 then failures := failures + 1; end if;
    for k in 1 to 2 loop
      result := conv(w);
      if result /= 0 then failures := failures + 1; end if;
    end loop;
    if std.env.GetVhdlAssertCount(warning) - before /= 3 then
      failures := failures + 1;
    end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL count " & natural'image(failures);
    end if;
    wait;
  end process;
end architecture;
