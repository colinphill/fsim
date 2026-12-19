-- fsim: top=bf_vhdl_results_to_interpreted_caller(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.4, 4.2.1, 4.2.2: a call has the value the function
-- returns and an out or inout actual the value its formal ends with, also
-- when the calling process runs on another tier than the subprogram's
-- generated code (here null vectors as actuals keep it from compiling) and
-- for the calls after the code was compiled (KF-1219-13).
entity bf_vhdl_results_to_interpreted_caller is
end entity;

architecture sim of bf_vhdl_results_to_interpreted_caller is
  function length_of(x : bit_vector) return integer is
  begin
    return x'length;
  end function;

  function sum(a, b : integer) return integer is
    variable t : integer;
  begin
    t := a;
    t := t + b;
    return t;
  end function;

  procedure step(n : in integer; acc : inout integer; twice : out integer) is
    variable t : integer;
  begin
    t := acc + n;
    acc := t;
    twice := 2 * t;
  end procedure;
begin
  process
    variable v : bit_vector(6 downto 0) := "1010101";
    variable acc, want, twice : integer := 0;
    variable bad_length, bad_sum, bad_step : natural := 0;
  begin
    for i in 1 to 3000 loop
      if length_of(v) /= 7 or length_of(b"") /= 0 or length_of(v(i mod 7 downto 0)) /= i mod 7 + 1 then
        bad_length := bad_length + 1;
      end if;
      if sum(i, 3 * i) /= 4 * i then
        bad_sum := bad_sum + 1;
      end if;
      want := want + i mod 5;
      step(i mod 5, acc, twice);
      if acc /= want or twice /= 2 * want then
        bad_step := bad_step + 1;
        acc := want;
      end if;
    end loop;
    report "wrong lengths " & integer'image(bad_length) & " sums " & integer'image(bad_sum)
      & " steps " & integer'image(bad_step);
    assert bad_length = 0 and bad_sum = 0 and bad_step = 0 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
