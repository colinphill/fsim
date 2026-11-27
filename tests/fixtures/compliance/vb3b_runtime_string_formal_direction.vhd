-- fsim: top=vb3b_runtime_string_formal_direction(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.3, 6.6.2, 8.4: 'ASCENDING, 'LEFT, 'RIGHT, 'LOW and
-- 'HIGH of an unconstrained STRING formal are those of the actual, and an
-- alias `string(1 to v'length) is v` views the formal from 1 ascending: its
-- element i is the formal's element at position i from the left, whatever
-- the formal's direction. The functions run from a caller's constant
-- initializer (a deferred callable body), as in nvc array14 (UVVM
-- string_methods_pkg).
-- Run on Vivado xsim 2025.2.1 (xvhdl --2008): PASS. Probe values there:
-- img "true 1 2 1 2 true 66 1", d "false 7 5 5 7 true 02 2",
-- u "true 5 7 5 7 true 07 3", rev "false 3 1 1 3 true 09 2",
-- dslice "false 6 5 5 6 true 42 1".
entity vb3b_runtime_string_formal_direction is
end entity;

architecture t of vb3b_runtime_string_formal_direction is
  function attrs(vector : string) return string is
    alias a_vector : string(1 to vector'length) is vector;
  begin
    return boolean'image(vector'ascending) & " " & integer'image(vector'left)
      & " " & integer'image(vector'right) & " " & integer'image(vector'low)
      & " " & integer'image(vector'high) & " " & boolean'image(a_vector'ascending)
      & " " & a_vector(1) & a_vector(vector'length);
  end;
  function first_nonzero(vector : string) return natural is
    alias a_vector : string(1 to vector'length) is vector;
  begin
    for i in a_vector'left to a_vector'right loop
      if a_vector(i) /= '0' then
        return i;
      end if;
    end loop;
    return 0;
  end;
  function adj(val : string) return string is
    alias a_val : string(1 to val'length) is val;
    constant lm : natural := first_nonzero(a_val);
    constant at1 : string := attrs(val);
  begin
    return at1 & " " & integer'image(lm);
  end;
  function rev return string is
    variable r : string(3 downto 1) := "0x9";
  begin
    return r;
  end;
begin
  process
    variable d : string(7 downto 5) := "042";
    variable u : string(5 to 7) := "007";
  begin
    assert adj(integer'image(66)) = "true 1 2 1 2 true 66 1" severity failure;
    assert adj(d) = "false 7 5 5 7 true 02 2" severity failure;
    assert adj(u) = "true 5 7 5 7 true 07 3" severity failure;
    assert adj(rev) = "false 3 1 1 3 true 09 2" severity failure;
    assert adj(d(6 downto 5)) = "false 6 5 5 6 true 42 1" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
