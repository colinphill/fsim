-- fsim: top=m43_generate_string_boolean_vector_elements(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 11.8, 8.4, 16.3, 6.5.6.2: an element of a STRING or
-- BOOLEAN_VECTOR constant or generic constant is globally static, so it
-- selects an if-generate branch. A STRING element is the CHARACTER at its
-- index's offset in the object's index range (ascending or descending); a
-- generic takes its actual's value (a provided constant, an aggregate) or
-- its default, and an unconstrained formal its actual's bounds. A process
-- reads the same values.
-- Values from the LRM, confirmed on Vivado xsim 2025.2.1.
entity m43_generate_string_boolean_vector_elements_cell is
  generic (bo : boolean_vector(1 to 2) := (false, true);
           sc : string(1 to 3) := "abc";
           su : string;
           e_bo : boolean;
           e_sc : boolean;
           e_su : boolean);
end entity;

architecture sim of m43_generate_string_boolean_vector_elements_cell is
  signal h_bo, h_sc, h_su : boolean := false;
begin
  g_bo : if bo(2) and not bo(1) generate
    h_bo <= true;
  end generate;
  g_sc : if sc(2) = 'b' generate
    h_sc <= true;
  end generate;
  g_su : if su(6) = 'y' generate
    h_su <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert h_bo = e_bo and h_sc = e_sc and h_su = e_su
      and (bo(2) and not bo(1)) = e_bo and (sc(2) = 'b') = e_sc
      and (su(6) = 'y') = e_su
      report "FAIL cell " & sc & " " & su & " bo=" & boolean'image(bo(1))
        & boolean'image(bo(2)) & " h=" & boolean'image(h_bo)
        & boolean'image(h_sc) & boolean'image(h_su)
      severity failure;
    wait;
  end process;
end architecture;

entity m43_generate_string_boolean_vector_elements is
end entity;

architecture sim of m43_generate_string_boolean_vector_elements is
  constant s : string(1 to 3) := "xyz";
  constant sd : string(3 downto 1) := "xyz";
  constant k : boolean_vector(1 to 2) := (false, true);
  constant kx : boolean_vector(1 to 2) := (true, true);
  constant w1 : string(5 to 7) := "xyz";
  constant w2 : string(5 to 7) := "xqz";
  signal t1, t2, t3, t4, t5 : boolean := false;
begin
  g1 : if s(2) = 'y' generate
    t1 <= true;
  end generate;
  g2 : if s(3) = 'y' generate
    t2 <= true;
  end generate;
  g3 : if sd(3) = 'x' and sd(1) = 'z' generate
    t3 <= true;
  end generate;
  g4 : if s(1) /= 'q' generate
    t4 <= true;
  end generate;
  g5 : if k(2) and not k(1) generate
    t5 <= true;
  end generate;
  u1 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (su => w1, e_bo => true, e_sc => true, e_su => true);
  u2 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (bo => kx, sc => "pqr", su => w2,
                 e_bo => false, e_sc => false, e_su => false);
  u3 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (bo => k, sc => "xbz", su => w1,
                 e_bo => true, e_sc => true, e_su => true);
  u4 : entity work.m43_generate_string_boolean_vector_elements_cell
    generic map (bo => (true, false), su => w1,
                 e_bo => false, e_sc => true, e_su => true);
  process
  begin
    wait for 2 ns;
    assert t1 and not t2 and t3 and t4 and t5
      report "FAIL top " & boolean'image(t1) & boolean'image(t2)
        & boolean'image(t3) & boolean'image(t4) & boolean'image(t5)
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
