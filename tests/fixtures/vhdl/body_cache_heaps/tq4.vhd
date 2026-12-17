-- SPDX-License-Identifier: Apache-2.0
use work.q1.all; use work.q2.all; use work.q3.all;
entity tq is end entity;
architecture a of tq is
  type loc_t is array (natural range <>) of bit; type loc_p is access loc_t; type e is (x1, x2);
begin
  process
    variable a, a2 : a_p; variable b, b2 : b_p; variable s : integer := 0;
  begin
    b2 := new b_t(1 to 3); b2.all := (7, 8, 9);
    a2 := new a_t(1 to 2); a2.all := (5, 6);
    for i in 1 to 6 loop
      g(a, b, i);
      if i = 3 then b2 := new b_t(5 to 6); b2.all := (70, 80); end if;
      if i = 4 then a2 := new a_t(1 to 4); a2.all := (1, 2, 3, 4); end if;
      s := s + a(0) + a(2) + a2(a2'high) + b2(b2'low);
      if b /= null then s := s + b(0) + b(1); end if;
    end loop;
    report "s=" & integer'image(s) & " a=" & integer'image(a'length) & " b=" & integer'image(b'length);
    wait;
  end process;
end architecture;
