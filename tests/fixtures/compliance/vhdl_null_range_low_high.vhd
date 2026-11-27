-- fsim: top=vhdl_null_range_low_high(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2, 16.2.3: T'LOW is T'LEFT for an ascending range and
-- T'RIGHT for a descending one, T'HIGH the other bound; for a null range
-- (5 to 2, 2 downto 5) 'LOW is 5 and 'HIGH is 2, never the bounds' minimum
-- and maximum. Static and dynamic scalar and array subtypes, objects, a
-- formal, a floating-point subtype and a case choice (the constants, generic
-- actual and signal bound the specialization folds:
-- vhdl_null_range_low_high_static). Values confirmed on Vivado xsim
-- 2025.2.1.
entity vhdl_null_range_low_high is
end entity;

architecture t of vhdl_null_range_low_high is
  subtype nsub is integer range 5 to 2;
  subtype nd is integer range 2 downto 5;
  type arr is array (integer range <>) of bit;
  subtype na is arr(5 to 2);
  subtype nad is arr(2 downto 5);
  subtype nr is real range 5.0 to 2.0;
  constant ca : bit_vector(5 to 2) := (others => '0');
  function f(v : bit_vector) return string is
  begin
    return integer'image(v'low) & " " & integer'image(v'high) & " "
      & integer'image(v'left) & " " & integer'image(v'right) & " "
      & integer'image(v'length);
  end function;
  procedure check(name : string; low, high : integer) is
  begin
    assert low = 5 and high = 2
      report name & ": " & integer'image(low) & " " & integer'image(high)
      severity failure;
  end procedure;
begin
  process
    variable lo : integer := 5;
    variable hi : integer := 2;
    variable va : bit_vector(lo to hi);
    variable vd : bit_vector(hi downto lo);
    subtype ds is integer range lo to hi;
    subtype dd is integer range hi downto lo;
    variable i1, i2 : integer;
    variable x : integer := 5;
    variable hit : boolean := false;
  begin
    check("S nsub", nsub'low, nsub'high);
    check("S nd", nd'low, nd'high);
    check("S na", na'low, na'high);
    check("S nad", nad'low, nad'high);
    check("S ca", ca'low, ca'high);
    check("D va", va'low, va'high);
    check("D vd", vd'low, vd'high);
    i1 := ds'low; i2 := ds'high;
    check("D ds", i1, i2);
    i1 := dd'low; i2 := dd'high;
    check("D dd", i1, i2);
    assert f(ca) = "5 2 5 2 0" report "F ca: " & f(ca) severity failure;
    assert f(va) = "5 2 5 2 0" report "F va: " & f(va) severity failure;
    assert nr'low = 5.0 and nr'high = 2.0
      report "R nr: " & real'image(nr'low) & " " & real'image(nr'high)
      severity failure;
    case x is
      when nsub'low => hit := true;
      when others => hit := false;
    end case;
    assert hit report "K case: other" severity failure;
    wait for 1 ns;
    report "PASS";
    wait;
  end process;
end architecture;
