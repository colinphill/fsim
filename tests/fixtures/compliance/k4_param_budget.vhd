-- fsim: top=k4_param_budget(a) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.6, 5.3.2.2 e), 9.4.3, 4.2.2.2: one subprogram called
-- with many distinct static widths (80 through a for-generate, plus
-- literals) and many distinct actual shapes (slices of one constant). A
-- tool that specializes the body per static actual, or per shape, may stop
-- after some budget of variants; the answer of every call must be the same
-- for every width on both sides of that budget, as the formal is not static
-- (9.4.3) and the call's elaboration (14.6) is defined by its actuals alone.
entity k4_param_budget is
end entity;

architecture a of k4_param_budget is

  -- number of '1' bits of an all-ones vector minus its width: 0 for any n
  function w(n : natural) return integer is
    variable v : bit_vector(n - 1 downto 0) := (others => '1');
    variable c : integer := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then c := c + 1; end if;
    end loop;
    return c - n;
  end function;

  -- same through an unconstrained formal, whatever the slice
  function ws(a : bit_vector) return integer is
    alias b : bit_vector(1 to a'length) is a;
    variable c : integer := 0;
  begin
    for i in b'range loop
      if b(i) = '1' then c := c + 1; end if;
    end loop;
    return c - a'length;
  end function;

  constant ones : bit_vector(1 to 100) := (others => '1');
  signal   ok   : bit_vector(1 to 80) := (others => '0');
begin
  g : for i in 1 to 80 generate
    process
    begin
      assert w(i) = 0 severity failure;
      assert ws(ones(1 to i)) = 0 severity failure;
      assert ws(ones(101 - i to 100)) = 0 severity failure;
      ok(i) <= '1';
      wait;
    end process;
  end generate;

  process
  begin
    wait for 1 ns;
    assert w(1) = 0 and w(2) = 0 and w(17) = 0 and w(100) = 0 severity failure;
    assert ws(ones) = 0 severity failure;
    assert ok = (ok'range => '1') severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
