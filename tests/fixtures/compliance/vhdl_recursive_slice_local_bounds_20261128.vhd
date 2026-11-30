-- fsim: top=vhdl_recursive_slice_local_bounds_20261128(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 4.2.2.2, 8.5: an actual of an unconstrained array formal
-- gives the formal its index range, on every call. A recursive function
-- whose recursive actuals are slices with a bound computed in a local
-- variable (m := v'left + v'length / 2; bsum(v(v'left to m - 1))) passes
-- each slice with its own bounds, so the halving sum of 1..6 is 21, with
-- the variable assigned in the body and initialized in its declaration,
-- and with a result kept in a variable. Vivado xsim 2025.2.1 passes every
-- check.
entity vhdl_recursive_slice_local_bounds_20261128 is
end entity;

architecture sim of vhdl_recursive_slice_local_bounds_20261128 is
  type iv is array (natural range <>) of integer;
  function bsum(v : iv) return integer is
    variable m : integer;
  begin
    if v'length = 1 then
      return v(v'left);
    end if;
    m := v'left + v'length / 2;
    return bsum(v(v'left to m - 1)) + bsum(v(m to v'right));
  end function;
  function csum(v : iv) return integer is
    variable m : integer := v'left + v'length / 2;
    variable x : integer;
  begin
    if v'length = 1 then
      return v(v'left);
    end if;
    x := csum(v(v'left to m - 1));
    return x + csum(v(m to v'right));
  end function;
  constant c : iv(1 to 6) := (1, 2, 3, 4, 5, 6);
begin
  process
  begin
    assert bsum(c) = 21 report "FAIL: bsum" severity failure;
    assert csum(c) = 21 report "FAIL: csum" severity failure;
    report "bsum=" & integer'image(bsum(c)) & " csum=" & integer'image(csum(c));
    report "PASS";
    wait;
  end process;
end architecture;
