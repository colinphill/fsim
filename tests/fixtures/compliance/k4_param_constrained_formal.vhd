-- fsim: top=k4_param_constrained_formal(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2 e) 1), 14.6, 4.2.2.2, 9.4.3: a formal declared
-- with a CONSTRAINED subtype keeps its own constraint; the actual only has to
-- match it in length (an implicit subtype conversion, 4.2.2.2 / 14.6).
-- Called as f(x(7 downto 4)) for a : bit_vector(1 to 4), a'left = 1,
-- a'right = 4, a'ascending is true and a(1) is the actual's LEFT element
-- x(7). Only an unconstrained formal takes the index range of its actual
-- (5.3.2.2 e) 3)). The result of cp is an unconstrained array whose length
-- derives from a (r : bit_vector(a'left to a'right)), so its shape proof
-- must also use the formal's own range: 1 to 4.
entity k4_param_constrained_formal is
end entity;

architecture a of k4_param_constrained_formal is
  function fl(a : bit_vector(1 to 4)) return integer is
  begin
    return a'left;
  end function;
  function fr(a : bit_vector(1 to 4)) return integer is
  begin
    return a'right;
  end function;
  function fa(a : bit_vector(1 to 4)) return boolean is
  begin
    return a'ascending;
  end function;
  function fe(a : bit_vector(1 to 4)) return bit is
  begin
    return a(1);
  end function;
  function cp(a : bit_vector(1 to 4)) return bit_vector is
    variable r : bit_vector(a'left to a'right) := a;
  begin
    return r;
  end function;

  constant x : bit_vector(7 downto 0) := "10100101";
begin
  process
    variable t : bit_vector(1 to 4);
  begin
    -- x(7 downto 4) = "1010": x(7)='1', x(6)='0', x(5)='1', x(4)='0'
    assert fl(x(7 downto 4)) = 1 report "a'left" severity failure;
    assert fr(x(7 downto 4)) = 4 report "a'right" severity failure;
    assert fa(x(7 downto 4)) report "a'ascending" severity failure;
    assert fe(x(7 downto 4)) = '1' report "a(1)" severity failure;
    assert fe(x(3 downto 0)) = '0' report "a(1) low" severity failure;
    -- result shape: the length derives from a, the bounds from a's own range
    assert cp(x(7 downto 4))'left = 1 report "cp left" severity failure;
    assert cp(x(7 downto 4))'right = 4 report "cp right" severity failure;
    assert cp(x(7 downto 4))'length = 4 report "cp length" severity failure;
    assert cp(x(7 downto 4))(1) = '1' report "cp(1)" severity failure;
    assert cp(x(7 downto 4))(2) = '0' report "cp(2)" severity failure;
    t := cp(x(7 downto 4));
    assert t = "1010" report "cp value" severity failure;
    assert cp(x(7 downto 4)) = "1010" report "cp compare" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
