-- fsim: top=bf_vhdl_two_state_code_after_kernel_bytecode_run(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A process's value at a rising edge (IEEE 1076-2008 14.7.3) with a function
-- call whose actual (bus_d) is 'U' at the first edges and known later: the
-- function reads the actual's current value at every call. (A run before
-- the process's compiled code was ready left X marks in registers the
-- compiled code then trusted as known: chk saw bus_d all unknown.)
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity bf_vhdl_two_state_code_after_kernel_bytecode_run is end;
architecture sim of bf_vhdl_two_state_code_after_kernel_bytecode_run is
  signal clk : std_logic := '0';
  signal bus_d : std_logic_vector(7 downto 0) := (others => 'U');
  signal ack, req : std_logic := '0';
  signal res : integer := 0;
  signal stop : boolean := false;
  procedure xfer(signal c : in std_logic; signal d : inout std_logic_vector(7 downto 0); signal rq : out std_logic; signal ak : in std_logic;
                 val : in integer; got : out integer; variable st : inout integer) is
    variable t, u, w : integer := 0;
  begin
    t := val * 3 + st;
    u := t mod 256;
    wait until rising_edge(c);
    d <= std_logic_vector(to_unsigned(u, 8));
    rq <= '1';
    w := 0;
    while ak /= '1' loop
      wait until rising_edge(c);
      w := w + 1;
      t := t + w;
      exit when w > 5;
    end loop;
    rq <= '0';
    u := 0;
    for i in d'range loop
      if d(i) = '1' then u := u + 2 ** i; elsif d(i) /= '0' then u := u - 1; end if;
    end loop;
    got := u + t;
    st := st + w + 1;
    wait until rising_edge(c);
  end procedure;
  function chk(d : std_logic_vector(7 downto 0); a : std_logic) return integer is
    variable n, t : integer := 0;
  begin
    for i in 0 to 7 loop t := i + n; if d(i) = '1' then n := n + t; end if; end loop;
    if a = '1' then return n + t; end if;
    return n - t;
  end function;
begin
  clk <= not clk after 5 ns when not stop else '0';
  process
    variable got, st : integer := 0;
  begin
    for n in 0 to 12 loop
      xfer(clk, bus_d, req, ack, n * 17, got, st);
      if n mod 4 = 3 then bus_d(n mod 8) <= 'X'; wait for 3 ns; end if;
    end loop;
    stop <= true;
    wait;
  end process;
  process (clk)
    variable cnt : integer := 0;
  begin
    if rising_edge(clk) then
      cnt := cnt + 1;
      if req = '1' and cnt mod 3 /= 0 then ack <= '1'; else ack <= '0'; end if;
      res <= chk(bus_d, ack) + cnt;
    end if;
  end process;
  process (res, stop)
    variable sum : integer := 0;
  begin
    if stop then
      assert sum = 970978 report "sum=" & integer'image(sum) severity failure;
      report "PASS";
    else
      sum := (sum * 31 + res + 1000) mod 1000003;
    end if;
  end process;
end;
