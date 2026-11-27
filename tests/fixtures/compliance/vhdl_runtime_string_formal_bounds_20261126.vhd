-- fsim: top=vhdl_runtime_string_formal_bounds_20261126(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2, 5.3.2.2, 6.5.6.2, 16.2.3: an unconstrained STRING
-- formal takes the index range and direction of its actual, also when the
-- actual's bounds are known only at run time (a slice with a variable bound,
-- a slice of a formal, a local whose constraint reads a formal), in both
-- directions and through a chain of calls; 'LEFT, 'RIGHT, 'LOW, 'HIGH,
-- 'ASCENDING, 'RANGE and indexing read that range. Expected values from the
-- LRM; also run on Vivado xsim 2025.2.1 (xvhdl --2008), which prints the
-- same three strings.
entity vhdl_runtime_string_formal_bounds_20261126 is
end entity;

architecture t of vhdl_runtime_string_formal_bounds_20261126 is
  function attrs(v : string) return string is
    variable acc : string(1 to 2);
    variable n : natural := 0;
  begin
    for i in v'range loop
      n := n + 1;
    end loop;
    acc := v(v'left) & v(v'right);
    return integer'image(v'left) & " " & integer'image(v'right) & " "
      & integer'image(v'low) & " " & integer'image(v'high) & " "
      & integer'image(boolean'pos(v'ascending)) & " "
      & integer'image(n) & " " & acc;
  end;
  function fwd(w : string) return string is
  begin
    return attrs(w);
  end;
  function slc(val : string) return string is
    variable k : integer := 2;
  begin
    return attrs(val(k to val'length)) & " | " & attrs(val(2 to 3))
      & " | " & fwd(val(k to 3));
  end;
  function loc(val : string) return string is
    variable t : string(val'length + 4 downto 5);
    variable u : string(val'length + 4 to val'length + 6);
  begin
    t := val;
    u := val;
    return integer'image(t'left) & " " & integer'image(t'right) & " "
      & t(7) & t(5) & " " & integer'image(u'left) & " " & u(u'right)
      & " | " & attrs(t) & " | " & fwd(u);
  end;
  function dn(val : string) return string is
    variable k : integer := 6;
  begin
    return attrs(val(k downto 5));
  end;
begin
  process
    variable d : string(7 downto 5) := "042";
  begin
    assert slc(integer'image(1234))
      = "2 4 2 4 1 3 24 | 2 3 2 3 1 2 23 | 2 3 2 3 1 2 23"
      report "slice: " & slc(integer'image(1234)) severity error;
    assert loc(integer'image(123))
      = "7 5 13 7 3 | 7 5 5 7 0 3 13 | 7 9 7 9 1 3 13"
      report "local: " & loc(integer'image(123)) severity error;
    assert dn(d) & " | " & fwd(d)
      = "6 5 5 6 0 2 42 | 7 5 5 7 0 3 02"
      report "down: " & dn(d) & " | " & fwd(d) severity error;
    report "PASS";
    wait;
  end process;
end architecture;
