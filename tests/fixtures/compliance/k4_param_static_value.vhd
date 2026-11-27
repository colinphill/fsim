-- fsim: top=k4_param_static_value(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.6 b), 5.3.2.2, 9.4.3, 4.2.2.2: the declarative part of a
-- subprogram body is elaborated at each call (14.6), so a scalar formal
-- (passed by copy, 4.2.2.2) may bound a local subtype and a loop range even
-- though the formal is never a static expression (9.4.3: it denotes a
-- dynamically elaborated entity). Whichever way a tool folds the actual
-- into the body, every call must see its own value. Checked for a function
-- and for a procedure, with direct recursion whose static actual changes at
-- each level.
entity k4_param_static_value is
end entity;

architecture a of k4_param_static_value is

  function fsum(n : integer) return integer is
    subtype t is integer range 0 to n - 1;
    variable r : bit_vector(n - 1 downto 0) := (others => '1');
    variable s : integer := 0;
  begin
    for i in 0 to n - 1 loop
      s := s + i;
    end loop;
    return s * 1000 + r'length * 10 + t'high;
  end function;

  procedure psum(n : in integer; res : out integer) is
    subtype t is integer range 0 to n - 1;
    variable r : bit_vector(n - 1 downto 0) := (others => '1');
    variable s : integer := 0;
  begin
    for i in 0 to n - 1 loop
      s := s + i;
    end loop;
    res := s * 1000 + r'length * 10 + t'high;
  end procedure;

  -- direct recursion, the static actual changes at each level
  function rec(n : integer) return integer is
    variable v : bit_vector(n - 1 downto 0);
  begin
    if n <= 0 then
      return 0;
    end if;
    return v'length + rec(n - 1);
  end function;

  procedure prec(n : in integer; res : out integer) is
    variable v : bit_vector(n - 1 downto 0);
    variable sub : integer;
  begin
    if n <= 0 then
      res := 0;
    else
      prec(n - 1, sub);
      res := v'length + sub;
    end if;
  end procedure;

begin
  process
    variable r : integer;
  begin
    assert fsum(4) = 6043 severity failure;
    assert fsum(5) = 10054 severity failure;
    assert fsum(1) = 10 severity failure;
    assert fsum(4) = 6043 severity failure;
    psum(4, r);
    assert r = 6043 severity failure;
    psum(5, r);
    assert r = 10054 severity failure;
    psum(4, r);
    assert r = 6043 severity failure;
    assert rec(5) = 15 severity failure;
    assert rec(3) = 6 severity failure;
    assert rec(0) = 0 severity failure;
    prec(5, r);
    assert r = 15 severity failure;
    prec(3, r);
    assert r = 6 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
