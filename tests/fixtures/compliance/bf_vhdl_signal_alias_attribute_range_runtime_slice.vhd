-- fsim: top=bf_vhdl_signal_alias_attribute_range_runtime_slice(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- An alias of a signal constrained by a range attribute or a discrete
-- subtype name has that range (6.6.2), and an alias of such an alias its
-- range: its slices whose bounds only run time gives, null ones too, run in
-- that direction (8.5), not in the signal's.
entity bf_vhdl_signal_alias_attribute_range_runtime_slice is
end entity;
architecture sim of bf_vhdl_signal_alias_attribute_range_runtime_slice is
  function len(v : bit_vector) return string is
  begin
    return integer'image(v'length) & "[" & to_string(v) & "]";
  end function;
  subtype iup is integer range 0 to 7;
  signal sd : bit_vector(7 downto 0) := "10110010";
  signal sa : bit_vector(0 to 7) := "10110010";
  alias a1 : bit_vector(sa'range) is sd;
  alias a3 : bit_vector(sd'reverse_range) is sd;
  alias a7 : bit_vector(iup) is sd;
  alias b0 : bit_vector(1 to 8) is sd;
  alias b1 is b0;
  function pr(signal x : in bit_vector; p, q : integer) return string is
    alias xa : bit_vector(x'reverse_range) is x;
  begin
    return len(xa(p to q)) & len(xa(q to p));
  end function;
begin
  process
    variable p : integer := 2;
    variable q : integer := 4;
    variable failures : natural := 0;
    procedure check(got, want, tag : string) is
    begin
      if got /= want then
        report tag & ": got " & got & ", expected " & want severity error;
        failures := failures + 1;
      end if;
    end procedure;
  begin
    wait for 1 ns;
    check(len(a1(p to q)) & len(a1(q to p)) & len(a1(4 to 3)), "3[110]0[]0[]", "range attribute");
    check(len(a3(p to q)) & len(a3(q to p)) & len(a3(4 to 3)), "3[110]0[]0[]", "reverse range");
    check(len(a7(p to q)) & len(a7(q to p)) & len(a7(4 to 3)), "3[110]0[]0[]", "subtype name");
    check(len(b1(p to q)) & len(b1(q to p)) & len(b1(4 to 3)), "3[011]0[]0[]", "alias of alias");
    check(pr(sd, p, q), "3[110]0[]", "signal parameter");
    assert failures = 0 report "FAIL" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
