-- fsim: top=bf_vhdl_slice_signal_formal_element(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.2.3: a signal formal associated with a slice of its
-- actual (`va(2 downto 1)`) passes an element of itself (`h(0)`) on as a
-- signal actual: that element is the corresponding element of the slice
-- (`va(1)`), read and waited on as such.
entity bf_vhdl_slice_signal_formal_element is
end entity;

architecture sim of bf_vhdl_slice_signal_formal_element is
  signal va : bit_vector(3 downto 0) := "0010";
  procedure leaf(signal b : in bit; variable seen : out bit; variable woke : out time) is
  begin
    seen := b;
    wait on b for 20 ns;
    woke := now;
  end procedure;
  procedure mid(signal h : in bit_vector(1 downto 0); variable s0, s1 : out bit;
                variable w0 : out time) is
    variable ignored : time;
  begin
    leaf(h(0), s0, w0);
    leaf(h(1), s1, ignored);
  end procedure;
begin
  va <= "0000" after 5 ns;
  process
    variable s0, s1 : bit;
    variable w0 : time;
  begin
    mid(va(2 downto 1), s0, s1, w0);
    -- h(0) is va(1) ('1', changes at 5 ns); h(1) is va(2) ('0').
    if s0 = '1' and s1 = '0' and w0 = 5 ns then
      report "PASS";
    else
      report "FAIL s0=" & bit'image(s0) & " s1=" & bit'image(s1) & " w0=" & time'image(w0);
    end if;
    wait;
  end process;
end architecture;
