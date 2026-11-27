-- fsim: top=vhdl_dynamic_slice_attributes_20261126(test) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 16.2.3: the index range of a slice name is its
-- discrete range, whose bounds may be known only at run time; 'LEFT,
-- 'RIGHT, 'LOW, 'HIGH, 'LENGTH and 'ASCENDING of the slice are computed
-- from its bounds and written direction when the name is evaluated, and a
-- null slice has length 0. Values verified on Vivado xsim 2025.2.1.
entity vhdl_dynamic_slice_attributes_20261126 is
end entity;

architecture test of vhdl_dynamic_slice_attributes_20261126 is
begin
  process
    variable v : bit_vector(0 to 15) := (others => '0');
    variable w : bit_vector(15 downto 0) := (others => '0');
    variable hi : integer := 3;
    variable lo : integer := 1;
    variable n : integer;
  begin
    n := v(0 to hi)'length;
    report "n=" & integer'image(n);
    assert n = 4 report "wrong ascending slice length" severity failure;
    report "len=" & integer'image(v(lo to hi)'length);
    assert v(lo to hi)'length = 3 severity failure;
    report "left=" & integer'image(v(lo to hi)'left)
      & " right=" & integer'image(v(lo to hi)'right)
      & " low=" & integer'image(v(lo to hi)'low)
      & " high=" & integer'image(v(lo to hi)'high);
    assert v(lo to hi)'left = 1 and v(lo to hi)'right = 3 severity failure;
    assert v(lo to hi)'low = 1 and v(lo to hi)'high = 3 severity failure;
    assert v(lo to hi)'ascending severity failure;
    report "dleft=" & integer'image(w(hi downto lo)'left)
      & " dright=" & integer'image(w(hi downto lo)'right)
      & " dlow=" & integer'image(w(hi downto lo)'low)
      & " dhigh=" & integer'image(w(hi downto lo)'high)
      & " dlen=" & integer'image(w(hi downto lo)'length);
    assert w(hi downto lo)'left = 3 and w(hi downto lo)'right = 1
      severity failure;
    assert w(hi downto lo)'low = 1 and w(hi downto lo)'high = 3
      severity failure;
    assert w(hi downto lo)'length = 3 severity failure;
    assert not w(hi downto lo)'ascending severity failure;
    -- A null slice (hi to lo with hi > lo) has length 0.
    report "null=" & integer'image(v(hi to lo)'length)
      & " nleft=" & integer'image(v(hi to lo)'left);
    assert v(hi to lo)'length = 0 and v(hi to lo)'left = 3
      severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
