-- fsim: top=bf_vhdl_view_element_position(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2, 8.4: an alias with a subtype indication views a
-- whole STRING by position: element i of the alias is the object's element
-- at the position i has in the alias's index range, counted from the left,
-- whatever the direction of the object (here an unconstrained formal, its
-- actual's range, 4.2.2.2) and of the alias. Scans as UVVM's string methods
-- write them, through ascending and descending views not starting at 1.
entity bf_vhdl_view_element_position is
end entity;

architecture t of bf_vhdl_view_element_position is
  function find_up(c : character; v : string) return integer is
    alias a : string(10 to 9 + v'length) is v;
  begin
    for i in a'range loop
      if a(i) = c then
        return i;
      end if;
    end loop;
    return -1;
  end;
  function find_down(c : character; v : string) return integer is
    alias a : string(20 + v'length downto 21) is v;
  begin
    for i in a'range loop
      if a(i) = c then
        return i;
      end if;
    end loop;
    return -1;
  end;
  function ends(v : string) return string is
    alias a : string(v'length downto 1) is v;
  begin
    return a(a'left) & a(1);
  end;
begin
  process
    variable u : string(1 to 6) := "abc;de";
    variable d : string(6 downto 1) := "abc;de";
    variable w : string(8 downto 3) := "xy;zzz";
  begin
    assert find_up(';', u) = 13 severity failure;
    assert find_up(';', d) = 13 severity failure;
    assert find_up(';', w) = 12 severity failure;
    assert find_up('q', u) = -1 severity failure;
    assert find_down(';', u) = 23 severity failure;
    assert find_down(';', d) = 23 severity failure;
    assert find_down(';', w) = 24 severity failure;
    assert find_down('q', d) = -1 severity failure;
    assert ends(u) = "ae" severity failure;
    assert ends(d) = "ae" severity failure;
    assert ends(w) = "xz" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
