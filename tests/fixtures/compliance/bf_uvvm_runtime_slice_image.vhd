-- fsim: top=bf_uvvm_runtime_slice_image(t) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.5, 5.3.2.4, 16.8.2: TO_STRING of a slice whose bounds
-- are known only when the subprogram runs, of a variable of static length
-- and of an element of a designated array (the UVVM fifo/queue shape
-- `to_string(h(1)(nn - 1 downto 0))`). The image has the slice's elements
-- from its left bound. nvc 1.23.1 PASS; Vivado xsim 2025.2.1 rejects the
-- slice of the designated element with a "downto"/"to" direction error
-- (the element subtype is 7 downto 0).
library ieee;
use ieee.std_logic_1164.all;

entity bf_uvvm_runtime_slice_image is
end entity;

architecture t of bf_uvvm_runtime_slice_image is
  type t_fifo is array (natural range <>) of std_logic_vector(7 downto 0);
  type t_fifo_ptr is access t_fifo;

  procedure p(constant n : in natural; variable r1, r2, r3 : out string) is
    variable nn : natural := n;
    variable w : std_logic_vector(7 downto 0) := "10110011";
    variable b : bit_vector(0 to 7) := "01100101";
    variable h : t_fifo_ptr := new t_fifo'(0 to 2 => x"00");
  begin
    r1 := to_string(w(nn - 1 downto 0));
    r2 := to_string(b(nn - 2 to nn + 2));
    h(1) := "0101Z1HL";
    r3 := to_string(h(1)(nn - 1 downto 0));
    deallocate(h);
  end procedure;
begin
  process
    variable r1, r2, r3 : string(1 to 5);
  begin
    p(5, r1, r2, r3);
    assert r1 = "10011" report "FAIL variable slice: " & r1 severity failure;
    assert r2 = "00101" report "FAIL ascending slice: " & r2 severity failure;
    assert r3 = "1Z1HL" report "FAIL designated element slice: " & r3 severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
