-- fsim: top=bf_vhdl_null_range_string_aggregate(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.3.3: an aggregate's index range in a constrained
-- context is the context's. A STRING aggregate (OTHERS, or a named range
-- choice) initializing an object of a null subtype (string(1 to n) with
-- generic n = 0) is the null string; so is one assigned to it later.
entity bf_vhdl_null_range_string_aggregate is
  generic (n : natural := 0);
end entity;

architecture sim of bf_vhdl_null_range_string_aggregate is
begin
  process
    constant es : string(1 to n) := (others => 'x');
    variable vs : string(1 to n) := (others => ' ');
    variable ok : boolean := true;
    variable s3 : string(1 to n + 3) := (others => 'y');
  begin
    ok := ok and es'length = 0 and vs'length = 0;
    ok := ok and es = "" and vs = es;
    vs := (others => 'z');
    ok := ok and vs'length = 0;
    ok := ok and s3 = "yyy";
    if ok then
      report "PASS";
    else
      report "FAIL es'length=" & integer'image(es'length) & " s3=" & s3;
    end if;
    wait;
  end process;
end architecture;
