-- fsim: top=k4_param_nested(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.6, 5.3.2.2 e), 9.4.3, 4.2.2.2: a subprogram nested in
-- another sees the formals of the enclosing subprogram call that is
-- elaborating it (14.6): the scalar formal by value (4.2.2.2), the
-- unconstrained formal with the index range of that call's actual
-- (5.3.2.2 e) 3)). The formals are not static (9.4.3); two calls of the
-- parent with different actuals must give different results from the same
-- nested subprogram text.
entity k4_param_nested is
end entity;

architecture a of k4_param_nested is

  function outer(n : integer; a : bit_vector) return integer is
    subtype t is integer range 0 to n - 1;

    function inner(k : integer) return integer is
      variable v : bit_vector(n - 1 downto 0);
      variable w : bit_vector(a'range);
    begin
      return k + v'length * 100 + w'left * 10 + a'length * 1000 + t'high * 10000;
    end function;

    procedure bump(x : inout integer) is
      variable w : bit_vector(1 to a'length);
    begin
      x := x + n * 10 + w'length + a'right;
    end procedure;

    variable acc : integer := 0;
  begin
    bump(acc);
    return inner(acc) ;
  end function;

  signal s : bit_vector(5 downto 3) := "101";
  signal u : bit_vector(2 to 6) := "01010";
begin
  process
  begin
    -- n=4, a=s (5 downto 3): bump: 0 + 40 + 3 + 3 = 46
    --   inner(46) = 46 + 4*100 + 5*10 + 3*1000 + 3*10000
    assert outer(4, s) = 46 + 400 + 50 + 3000 + 30000 severity failure;
    -- n=2, a=u (2 to 6): bump: 0 + 20 + 5 + 6 = 31
    --   inner(31) = 31 + 2*100 + 2*10 + 5*1000 + 1*10000
    assert outer(2, u) = 31 + 200 + 20 + 5000 + 10000 severity failure;
    assert outer(4, s) = 46 + 400 + 50 + 3000 + 30000 severity failure;
    -- n=3, a=s(4 downto 3): bump: 30 + 2 + 3 = 35
    --   inner(35) = 35 + 300 + 40 + 2000 + 20000
    assert outer(3, s(4 downto 3)) = 35 + 300 + 40 + 2000 + 20000 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
