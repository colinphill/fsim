-- fsim: top=be_r5_vhdl_formal_conversion_constant_result(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.5.7.1, 14.7.3.3: a formal conversion `f(s)` converts the
-- value of the port s, and an actual part conversion `g(d)` of an inout port
-- converts the value of d, whether or not the function's result depends on
-- its argument. Here every conversion function returns a constant (an
-- architecture constant or a literal), so each converted signal takes that
-- value; the converted object is the conversion's source all the same (gate
-- BE R5: such a conversion was rejected, FSIM-ELAB-VHCOMP-009, as in VESTs
-- tc406-tc481 and nvc vests11). Vivado xsim 2025.2.1 and nvc 1.23.1 print
-- PASS.
entity be_r5_fccr_model is
  port (
    f1 : out integer := 3;
    f2 : inout integer := 3;
    f3 : in integer
  );
end entity;

architecture rtl of be_r5_fccr_model is
begin
  process
  begin
    wait for 1 ns;
    assert f3 = 3 report "FAIL f3 " & integer'image(f3) severity failure;
    assert f2 = 3 report "FAIL f2 " & integer'image(f2) severity failure;
    wait;
  end process;
end architecture;

entity be_r5_vhdl_formal_conversion_constant_result is
end entity;

architecture sim of be_r5_vhdl_formal_conversion_constant_result is
  constant c1 : boolean := true;
  function complex_scalar(s : boolean) return integer is
  begin
    return 3;
  end function;
  function scalar_complex(s : integer) return boolean is
  begin
    return c1;
  end function;
  component cmodel is
    port (
      f1 : out integer;
      f2 : inout integer;
      f3 : in integer
    );
  end component;
  for u1 : cmodel use entity work.be_r5_fccr_model(rtl);
  signal s1, s2, e1 : boolean;
  signal s3 : boolean := c1;
begin
  u1 : cmodel
    port map (
      scalar_complex(f1) => s1,
      scalar_complex(f2) => complex_scalar(s2),
      f3 => complex_scalar(s3)
    );
  u2 : entity work.be_r5_fccr_model(rtl)
    port map (
      scalar_complex(f1) => e1,
      f2 => open,
      f3 => 3
    );

  check : process
  begin
    wait for 2 ns;
    assert s1 = c1 and s2 = c1 and e1 = c1
      report "FAIL " & boolean'image(s1) & " " & boolean'image(s2) & " "
        & boolean'image(e1) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
