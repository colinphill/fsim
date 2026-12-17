-- fsim: top=bf_vhdl_mixed_shaped_program_copies(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.2: each unconstrained formal has its actual's index
-- range and value. One function with two unconstrained array formals is
-- called from sites whose second actual differs in shape (a 300-bit
-- descending vector, a 200-bit ascending one, a slice), so its program
-- copies hold one formal as a packed register and the other as a packed
-- register or a container. Each copy must run its own operations (audit r25
-- F1: a copy shared the operation-tier code of its program's other copy
-- after a deoptimization, and crashed).
entity bf_vhdl_mixed_shaped_program_copies is
end entity;

architecture sim of bf_vhdl_mixed_shaped_program_copies is
  function cnt2(a, b : bit_vector) return integer is
    variable t : integer := 0;
  begin
    for i in a'range loop
      t := (t * 3 + bit'pos(a(i))) mod 1000003;
    end loop;
    for i in b'range loop
      t := (t * 5 + bit'pos(b(i))) mod 1000003;
    end loop;
    return t;
  end function;
begin
  process
    variable w1 : bit_vector(0 to 199);
    variable w2 : bit_vector(299 downto 0);
    variable w3 : bit_vector(0 to 199);
    variable x : integer;
    variable sum : integer := 0;
  begin
    for i in w1'range loop
      w1(i) := bit'val(i mod 2);
      w3(i) := bit'val((i / 5) mod 2);
    end loop;
    for i in w2'range loop
      w2(i) := bit'val((i / 3) mod 2);
    end loop;
    for k in 1 to 3 loop
      x := cnt2(w1, w2);
      report "w1 w2 " & integer'image(x);
      sum := (sum * 7 + x) mod 1000003;
      x := cnt2(w1, w3);
      report "w1 w3 " & integer'image(x);
      sum := (sum * 7 + x) mod 1000003;
      x := cnt2(w1, w2(250 downto 100));
      report "w1 slice " & integer'image(x);
      sum := (sum * 7 + x) mod 1000003;
      w1(k) := not w1(k);
    end loop;
    report "sum " & integer'image(sum);
    assert sum = 145891 report "mixed shaped copies: sum " & integer'image(sum) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
