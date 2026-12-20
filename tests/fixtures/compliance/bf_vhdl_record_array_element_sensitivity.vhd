-- fsim: top=bf_vhdl_record_array_element_sensitivity std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.3, 8.4, 10.2, 16.2.4: an element or slice of an array inside a record signal is that part of the
-- signal in a sensitivity list, a wait statement, a signal attribute and a signal parameter.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_record_array_element_sensitivity is
end entity;

architecture sim of bf_vhdl_record_array_element_sensitivity is
  type rec is record
    a : std_logic_vector(7 downto 0);
    n : integer;
  end record;
  type recs is array (0 to 1) of rec;
  type counts is array (1 to 12) of integer;
  signal q : rec := ((others => '0'), 0);
  signal z : recs := (others => ((others => '0'), 0));
  signal c : counts := (others => 0);

  procedure follow(signal s : in std_logic; signal n : inout integer) is
  begin
    loop
      wait on s;
      n <= n + 1;
    end loop;
  end procedure;

  procedure follow_part(signal s : in std_logic_vector; signal n : inout integer) is
  begin
    loop
      wait on s;
      n <= n + 1;
    end loop;
  end procedure;
begin
  process (q.a(3)) begin c(1) <= c(1) + 1; end process;
  process (q.a(4 downto 3)) begin c(2) <= c(2) + 1; end process;
  process (z(1).a(3)) begin c(3) <= c(3) + 1; end process;
  process begin wait on q.a(3); c(4) <= c(4) + 1; end process;
  process begin wait until q.a(3) = '1'; c(5) <= c(5) + 1; end process;
  process begin wait on q; if q.a(3)'event then c(6) <= c(6) + 1; end if; end process;
  process begin wait on q'transaction; if q.a(3)'active then c(7) <= c(7) + 1; end if; end process;
  process begin wait on q; if q.a(3)'last_event = 0 ns then c(8) <= c(8) + 1; end if; end process;
  process begin wait for 1 ns; if q.a(3)'delayed(1 ns) = '1' then c(9) <= c(9) + 1; end if; end process;
  process begin wait on q; if q.a(3)'last_value = '1' then c(10) <= c(10) + 1; end if; end process;
  follow(q.a(3), c(11));
  follow_part(q.a(4 downto 3), c(12));

  process
    constant want : counts := (4, 4, 4, 3, 2, 3, 3, 3, 7, 2, 3, 3);
  begin
    wait for 2 ns;
    q.a(3) <= '1';
    z(1).a(3) <= '1';
    wait for 2 ns;
    q.a(5) <= '1';
    q.n <= 8;
    z(0).a(3) <= '1';
    wait for 2 ns;
    q <= ((others => '0'), 8);
    z <= (others => ((others => '0'), 8));
    wait for 2 ns;
    q.n <= 0;
    q.a(0) <= '1';
    z(1).n <= 0;
    wait for 2 ns;
    q.a(3) <= '1';
    z(1).a <= (others => '1');
    wait for 3500 ps;
    for i in c'range loop
      assert c(i) = want(i)
        report "count " & integer'image(i) & " is " & integer'image(c(i)) & ", expected " & integer'image(want(i))
        severity note;
    end loop;
    assert c = want severity failure;
    report "ACCEPTED";
    std.env.finish;
  end process;
end architecture;
