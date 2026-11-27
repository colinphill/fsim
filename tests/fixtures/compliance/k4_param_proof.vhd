-- fsim: top=k4_param_proof(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2 e), 14.6, 9.4.3, 4.2.2.2, 9.3.4: the result of a
-- function whose return subtype is unconstrained has the shape that its
-- body computes from this call's actuals (the unconstrained formal takes the
-- actual's index range, 5.3.2.2 e) 3)). That shape decides the length of a
-- constrained target, the choice of an index into the result, a 'length or
-- 'range of the call, and a subtype bound written from the call. Formals
-- are not static (9.4.3), so each call is judged on its own actuals.
entity k4_param_proof is
end entity;

architecture a of k4_param_proof is
  -- result twice as long as the argument, indexed from 1
  function dbl(a : bit_vector) return bit_vector is
    variable r : bit_vector(1 to 2 * a'length);
    variable j : integer := 1;
  begin
    for i in a'range loop
      r(j) := a(i);
      r(j + 1) := a(i);
      j := j + 2;
    end loop;
    return r;
  end function;

  -- result keeps the argument's range
  function same(a : bit_vector) return bit_vector is
    variable r : bit_vector(a'range) := a;
  begin
    return r;
  end function;

  -- result length from a static integer actual
  function pad(n : natural) return bit_vector is
    variable r : bit_vector(1 to n) := (others => '1');
  begin
    return r;
  end function;

  constant c4   : bit_vector(7 downto 4) := "1001";
  constant c2   : bit_vector(0 to 1) := "10";
  constant d4   : bit_vector(1 to dbl(c4)'length) := dbl(c4);
  subtype s_dbl is bit_vector(1 to dbl(c2)'length);
  constant d2   : s_dbl := dbl(c2);
begin
  process
    variable t8 : bit_vector(1 to 8);
    variable t4 : bit_vector(1 to 4);
    variable v  : bit_vector(1 to pad(5)'length);
  begin
    assert d4'length = 8 severity failure;
    assert d4 = "11000011" severity failure;
    assert d2'length = 4 and d2 = "1100" severity failure;
    t8 := dbl(c4);
    assert t8 = "11000011" severity failure;
    t4 := dbl(c2);
    assert t4 = "1100" severity failure;
    -- indexing the result
    assert dbl(c4)(1) = '1' severity failure;
    assert dbl(c4)(3) = '0' severity failure;
    assert dbl(c4)(8) = '1' severity failure;
    assert dbl(c2)(2) = '1' and dbl(c2)(3) = '0' severity failure;
    assert dbl(c4)'length = 8 and dbl(c4)'left = 1 and dbl(c4)'right = 8 severity failure;
    -- result that keeps the argument's range, and a slice of the argument
    assert same(c4)'left = 7 and same(c4)'right = 4 severity failure;
    assert same(c4(6 downto 5))'left = 6 and same(c4(6 downto 5))'length = 2 severity failure;
    assert same(c4(6 downto 5))(5) = '0' severity failure;
    assert dbl(c4(6 downto 5)) = "0000" severity failure;
    assert dbl(same(c4(7 downto 6)))(2) = '1' severity failure;
    -- static integer actual decides the result length
    assert v'length = 5 severity failure;
    assert pad(3)'length = 3 and pad(7)'length = 7 severity failure;
    assert pad(0)'length = 0 severity failure;
    for i in 1 to 6 loop
      assert pad(i)'length = i severity failure;
    end loop;
    report "PASS";
    wait;
  end process;
end architecture;
