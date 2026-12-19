-- fsim: top=bf_vhdl_record_integer_element_beside_std_logic(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Elements of a record that also holds std_logic elements keep their own
-- types (IEEE 1076-2008 5.3.3): its INTEGER, INTEGER array and NATURAL
-- elements read by constant and computed indices take part in integer
-- arithmetic, and its std_logic_vector slice in a comparison.
library ieee; use ieee.std_logic_1164.all;
entity bf_vhdl_record_integer_element_beside_std_logic is end;
architecture sim of bf_vhdl_record_integer_element_beside_std_logic is
  type iv is array (natural range <>) of integer;
  type rec is record
    a : integer; b : std_logic_vector(7 downto 0); c : iv(0 to 3); s : std_logic; n : natural;
  end record;
begin
  process
    variable acc : integer := 0;
    variable r : rec := (1, "10010110", (1, 2, 3, 4), '1', 5);
  begin
    for q in 1 to 5 loop
      acc := acc + r.a + r.c(q mod 4) + r.c(2) + r.n;
      r.c(q mod 4) := acc mod 100;
      if r.b(3 downto 0) = "0110" and r.s = '1' then
        r.n := r.n + 1;
      end if;
    end loop;
    assert acc = 139 and r.n = 10 and r.c(1) = 39
      report "acc=" & integer'image(acc) & " n=" & integer'image(r.n) & " c1=" & integer'image(r.c(1))
      severity failure;
    report "PASS";
    wait;
  end process;
end;
