-- fsim: top=bf_vhdl_runtime_length_values(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 8.5, 9.2.3, 9.2.5, 10.6.2.1, 5.7, 16.7: values
-- whose length only their evaluation gives (the result of a function with
-- an unconstrained return type, a slice whose bounds are variables) as the
-- value assigned to a slice with run-time bounds (KF-1219-1), in
-- concatenations imaged by TO_STRING (KF-1219-4), and as the operand of a
-- STD_LOGIC_1164 conversion whose result is compared (KF-1219-5).
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_runtime_length_values is
end entity;

architecture sim of bf_vhdl_runtime_length_values is
  function part(v : std_logic_vector; lo, hi : natural) return std_logic_vector is
    variable r : std_logic_vector(0 to hi - lo);
  begin
    for i in r'range loop
      r(i) := v(lo + i);
    end loop;
    return r;
  end function;

  function ones(n : natural) return std_logic_vector is
    variable r : std_logic_vector(n - 1 downto 0) := (others => '1');
  begin
    r(0) := 'U';
    return r;
  end function;

  signal s : std_logic_vector(0 to 7) := (others => '-');
begin
  process
    constant u : std_logic_vector(0 to 7) := "0110Z1UX";
    constant x : std_logic_vector(0 to 7) := "0HLZ1011";
    variable e, want_e : std_logic_vector(0 to 7) := (others => '-');
    variable d, want_d : std_logic_vector(7 downto 0) := (others => '-');
    variable n : natural := 0;
  begin
    -- A call's result into slices of both directions, elements by position.
    for lo in 0 to 5 loop
      for len in 1 to 7 - lo loop
        e(0 to len - 1) := part(u, lo, lo + len - 1);
        d(lo + len downto lo + 1) := part(u, lo, lo + len - 1);
        for i in 0 to len - 1 loop
          want_e(i) := u(lo + i);
          want_d(lo + len - i) := u(lo + i);
        end loop;
        assert e = want_e report "e " & to_string(e) & " " & to_string(want_e)
          severity failure;
        assert d = want_d report "d " & to_string(d) & " " & to_string(want_d)
          severity failure;
        s(lo to lo + len - 1) <= part(u, 0, len - 1);
        wait for 1 ns;
        assert s(lo to lo + len - 1) = u(0 to len - 1) report "s " & to_string(s)
          severity failure;
      end loop;
    end loop;
    -- A concatenation with a call, as text.
    for k in 1 to 3 loop
      assert to_string(ones(k) & "Z") = to_string(ones(k)) & "Z" severity failure;
      assert to_string('0' & ones(k)) = "0" & to_string(ones(k)) severity failure;
      assert to_string(ones(k) & ones(k + 1)) = to_string(ones(k)) & to_string(ones(k + 1))
        severity failure;
    end loop;
    assert to_string(ones(3) & "Z") = "11UZ" severity failure;
    -- A conversion of a slice, compared with literals and images.
    for len in 1 to 8 loop
      if to_x01(x(0 to len - 1)) = "01" then
        n := n + len;
      end if;
      if to_x01(x(0 to len - 1)) /= "010" then
        n := n + 100;
      end if;
      if to_x01(x(0 to len - 1)) < "010" then
        n := n + 10000;
      end if;
    end loop;
    assert n = 20702 report "conversions " & integer'image(n) severity failure;
    assert to_string(to_x01(x(0 to n mod 7))) = "010X1" or n mod 7 /= 4
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
