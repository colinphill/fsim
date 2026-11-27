-- fsim: top=vhdl_alias_unconstrained_formal(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.6.2: an object alias of a formal of an unconstrained
-- array type, with no subtype indication or with the unconstrained type mark,
-- views the object with the object's own index ranges (c) 1), 2)); an
-- attribute of the alias is that of the object (d)), and an element of the
-- alias is the matching element of the object (e)). The formal's index range
-- is its actual's (4.2.2.2, 5.3.2.2): a string literal actual of BIT_VECTOR
-- has NATURAL'LEFT to NATURAL'LEFT + 3 ascending, 0 to 3 (9.3.2).
entity vhdl_alias_unconstrained_formal is
end entity;

architecture a of vhdl_alias_unconstrained_formal is
  -- the number of '1' elements, counted through each alias
  function ones(a : bit_vector) return integer is
    alias c is a;
    alias d : bit_vector is a;
    variable n : integer := 0;
  begin
    for i in c'range loop
      if c(i) = '1' then
        n := n + 1;
      end if;
    end loop;
    for i in d'range loop
      if d(i) = '1' then
        n := n + 10;
      end if;
    end loop;
    for i in c'reverse_range loop
      if d(i) = '1' then
        n := n + 100;
      end if;
    end loop;
    return n;
  end function;

  -- the bounds and length of the formal, read through its aliases
  function shape(a : bit_vector) return integer is
    alias c is a;
    alias d : bit_vector is a;
  begin
    assert c'length = a'length and d'length = a'length severity failure;
    assert c'left = a'left and d'right = a'right severity failure;
    assert c'ascending = a'ascending and d'ascending = a'ascending
      severity failure;
    return c'left * 100 + c'right * 10 + d'length;
  end function;

  procedure fill(variable v : out bit_vector) is
    alias c is v;
  begin
    for i in c'range loop
      c(i) := '1';
    end loop;
  end procedure;

  constant word : bit_vector(7 downto 0) := "01101001";
begin
  process
    variable w : bit_vector(3 downto 0) := "0000";
  begin
    assert ones("0110") = 222 severity failure;
    assert ones(word) = 444 severity failure;
    assert ones(word(7 downto 4)) = 222 severity failure;
    -- "0110": 0 to 3, length 4.
    assert shape("0110") = 34 severity failure;
    -- word(6 downto 4): 6 downto 4, length 3.
    assert shape(word(6 downto 4)) = 643 severity failure;
    fill(w);
    assert w = "1111" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
