-- fsim: top=vhdl_anonymous_interface_types(sim) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 6.4.2.1, 6.5.2, 6.5.7.1, 5.8.2, 5.8.5, 9.3.6: each object
-- of an interface declaration written with an unspecified type indication
-- has an anonymous type of its own, inferred from its actual: LEFT and
-- RIGHT of one identifier list take an INTEGER and a BOOLEAN actual; a
-- formal's own operations (VALUE + 1, VALUE - 1, relational, "=", the
-- implicit MINIMUM and MAXIMUM of 5.2.6) apply; conversion to INTEGER gives
-- its value to INTEGER contexts. Values
-- from the LRM (not verified on a commercial simulator: Vivado xsim
-- 2025.2.1 analyzes this source but its xelab stops with SIGSEGV on every
-- subprogram with an unspecified-type parameter; it takes an identifier
-- list as one type, so it rejects BOTH(INTEGER, BOOLEAN)).
entity anonymous_pair is
  port (
    left, right : in type is range <>;
    result : out integer);
end entity;

architecture rtl of anonymous_pair is
begin
  result <= integer(left) + integer(right);
end architecture;

entity vhdl_anonymous_interface_types is
end entity;

architecture sim of vhdl_anonymous_interface_types is
  function pair(left, right : type is range <>) return integer is
  begin
    return integer(left) + integer(right);
  end function;
  function smaller(value : type is range <>) return integer is
  begin
    if value < value + 1 then
      return integer(value - 1);
    end if;
    return integer(value);
  end function;
  function least(value : type is range <>) return integer is
  begin
    return integer(minimum(value, value - 1));
  end function;
  function most(value : type is range <>) return integer is
  begin
    return integer(maximum(value, value - 1));
  end function;
  procedure increment(variable value : inout type is range <>) is
  begin
    value := value + 1;
  end procedure;
  function both(left, right : type is private) return boolean is
  begin
    return left = left and right = right;
  end function;
  signal integer_value : integer := 1;
  signal boolean_value : boolean := true;
  signal a : integer := 2;
  signal b : integer := 3;
  signal sum : integer := 0;
begin
  u: entity work.anonymous_pair port map (left => a, right => b, result => sum);
  process
    variable failures : natural := 0;
    variable local : integer := 4;
  begin
    local := pair(local, local);
    if local /= 8 then failures := failures + 1; end if;
    increment(local);
    if local /= 9 then failures := failures + 1; end if;
    local := smaller(local);
    if local /= 8 then failures := failures + 1; end if;
    if least(local) /= 7 then failures := failures + 1; end if;
    if most(local) /= 8 then failures := failures + 1; end if;
    if not both(integer_value, boolean_value) then failures := failures + 1; end if;
    wait for 1 ns;
    if sum /= 5 then failures := failures + 1; end if;
    if failures = 0 then
      report "PASS";
    else
      report "FAIL " & integer'image(failures) severity error;
    end if;
    wait;
  end process;
end architecture;
