-- fsim: top=k3_loop_range_type(a) std=2019
-- SPDX-License-Identifier: Apache-2.0
-- A for loop over `T range L to R` declares its parameter of type T (IEEE
-- 1076-2019 10.10, 5.3.2.2): the parameter is assigned to an object of T,
-- and its image is an image of T.
entity k3_loop_range_type is end;
architecture a of k3_loop_range_type is
  type index is range 0 to 9;
  type color is (red, green, blue, white);
begin
  process
    variable v : index := 0;
    variable sum : integer := 0;
    variable c : color := red;
    variable n : natural := 0;
  begin
    for i in index range 0 to 5 loop
      v := i;
      sum := sum + index'pos(v);
    end loop;
    assert v = 5 report "last index " & index'image(v) severity failure;
    assert sum = 15 report "index sum " & integer'image(sum) severity failure;
    for i in index range 4 downto 2 loop
      v := i;
    end loop;
    assert v = 2 report "descending index " & index'image(v) severity failure;
    for k in color range green to blue loop
      c := k;
      n := n + 1;
    end loop;
    assert c = blue and n = 2 report "color loop" severity failure;
    for k in natural range 1 to 3 loop
      n := n + k;
    end loop;
    assert n = 8 report "natural loop " & integer'image(n) severity failure;
    report "PASS";
    wait;
  end process;
end;
