-- fsim: top=bf_vhdl_two_state_copy_unwritten_formals(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.1, 4.2.2.2: an inout formal not assigned on the
-- path a call takes gives its actual back the value it passed, 'U' and
-- 'X' included; an out formal not assigned gives its subtype's default
-- ('U', 4.2.2.2 NOTE 2; xsim agrees, nvc keeps the actual's value).
-- Procedures with a constant argument run as specialized copies
-- whose formals no operation reads (audit r27 G1/G2: the copies' fast
-- code dropped those values' unknown marks, giving '1' or "00001000").
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_two_state_copy_unwritten_formals is
end entity;

architecture sim of bf_vhdl_two_state_copy_unwritten_formals is
  procedure sp(k : in integer; n : in integer; v : inout std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := '1';
    end if;
  end procedure;

  procedure untouched(k : in integer; n : in integer; v : inout std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      acc := acc + 1;
    end if;
  end procedure;

  procedure always(k : in integer; n : in integer; v : inout std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := '1';
    else
      v := '0';
    end if;
  end procedure;

  procedure po(k, n : in integer; v : out std_logic; acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := '1';
    end if;
  end procedure;

  procedure pv(k, n : in integer; v : inout std_logic_vector(7 downto 0); acc : inout integer) is
  begin
    for i in 1 to n loop
      acc := acc + i;
    end loop;
    if k > 5 then
      v := "00001000";
    end if;
  end procedure;

  signal r : std_logic;
  signal clk : std_logic := '0';
begin
  r <= '0';
  r <= clk; -- 'X' once clk is '1'

  process
    variable v, x : std_logic;
    variable v8 : std_logic_vector(7 downto 0);
    variable acc, k : integer := 0;
    variable ok : boolean := true;
    procedure expect(tag : string; got, want : std_logic) is
    begin
      report tag & " " & std_logic'image(got);
      if got /= want then
        report tag & ": got " & std_logic'image(got) & ", expected " & std_logic'image(want)
          severity error;
        ok := false;
      end if;
    end procedure;
  begin
    clk <= '1';
    wait for 1 ns;
    x := r;
    k := 1;
    for round in 1 to 3 loop
      v := '0'; sp(k, 4, v, acc); expect("sp 0", v, '0');
      v := x; sp(k, 4, v, acc); expect("sp X", v, 'X');
      v := 'U'; sp(k, 4, v, acc); expect("sp U literal", v, 'U');
      v := 'X'; sp(k, 4, v, acc); expect("sp X literal", v, 'X');
      v := 'U'; sp(k + 8, 4, v, acc); expect("sp assigned", v, '1');
      v := 'U'; untouched(k, 4, v, acc); expect("untouched U literal", v, 'U');
      v := x; untouched(k, 4, v, acc); expect("untouched X", v, 'X');
      v := 'U'; always(k, 4, v, acc); expect("always", v, '0');
      v := x; always(k + 8, 4, v, acc); expect("always assigned", v, '1');
      v := '1'; po(k, 4, v, acc); expect("out unassigned", v, 'U');
      v := '0'; po(k + 8, 4, v, acc); expect("out assigned", v, '1');
      v8 := "0000X000"; pv(k, 4, v8, acc);
      report "pv " & to_string(v8);
      if v8 /= "0000X000" then
        report "pv: got " & to_string(v8) & ", expected 0000X000" severity error;
        ok := false;
      end if;
    end loop;
    report "acc " & integer'image(acc);
    if acc /= 360 then
      report "acc: got " & integer'image(acc) & ", expected 360" severity error;
      ok := false;
    end if;
    if ok then
      report "PASS";
    end if;
    wait;
  end process;
end architecture;
